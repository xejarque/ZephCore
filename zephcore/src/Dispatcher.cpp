#include <mesh/Dispatcher.h>

// ZEPHCORE: packet logging (MESH_PACKET_LOGGING) lives in the roles' logRx/logTx
// hooks, see helpers/PacketLog.h.

#include <math.h>

// ZEPHCORE: log module backing MESH_DEBUG_PRINTLN (see MeshCore.h).
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(zephcore_dispatcher, CONFIG_ZEPHCORE_LORA_LOG_LEVEL);

namespace mesh {

#define MIN_TX_BUDGET_AIRTIME_DIV  2      // require at least 1/N of estimated airtime as budget before TX

// ZEPHCORE: no MAX_RX_DELAY_MILLIS (no score-based RX delay: the adaptive
// contention window replaces it), no MIN_TX_BUDGET_RESERVE_MS (the budget gate
// lives in checkSend() only), no NOISE_FLOOR_CALIB_INTERVAL (the radio schedules
// its own sampling, see maintenanceLoop()).

// ZEPHCORE: out-of-line constructor (upstream's is inline in the header).
Dispatcher::Dispatcher(Radio& radio, MillisecondClock& ms, PacketManager& mgr)
  : _radio(&radio), _ms(&ms), _mgr(&mgr)
{
  outbound = NULL;
  outbound_priority = 0;
  total_air_time = rx_air_time = 0;
  foreign_air_time = foreign_rx_air = 0;  // ZEPHCORE
  next_tx_time = 0;
  cad_busy_start = 0;
  lbt_busy_start = 0;
  lbt_next_warn = 0;
  tx_budget_ms = 0;
  tx_budget_frac = 0;
  last_budget_update = 0;
  duty_cycle_window_ms = 0;
  _err_flags = 0;
  radio_nonrx_start = 0;
  prev_isrecv_mode = true;
  cad_offset_shadow = 0;
  cad_offset_shadow_valid = false;
  n_sent_flood = n_sent_direct = 0;
  n_recv_flood = n_recv_direct = 0;
  _tx_queued_cb = NULL;
  _tx_queued_user_data = NULL;
  _wake_cb = NULL;
  _wake_user_data = NULL;
  tx_wake_at = 0;
  tx_wake_armed = false;
  tx_contended = false;  // ZEPHCORE: ADR 0019, a due packet found the channel busy
  tx_hold = false;
}

void Dispatcher::begin() {
  n_sent_flood = n_sent_direct = 0;
  n_recv_flood = n_recv_direct = 0;
  _err_flags = 0;
  uint32_t now = (uint32_t)_ms->getMillis();
  radio_nonrx_start = now;

  duty_cycle_window_ms = getDutyCycleWindowMs();
  tx_budget_ms = getMaxTxBudgetMs();
  tx_budget_frac = 0;
  last_budget_update = now;
  next_tx_time = now;
  tx_hold = false;

  _radio->begin();
  prev_isrecv_mode = _radio->isInRecvMode();
}

// ZEPHCORE: duty cycle as a percentage (upstream: getAirtimeBudgetFactor()).
uint8_t Dispatcher::getDutyCyclePercent() const {
  return 10;   // EU 868 default
}

uint32_t Dispatcher::getMaxTxBudgetMs() const {
  uint8_t duty_pct = getDutyCyclePercent();
  if (duty_pct == 0 || duty_cycle_window_ms == 0) {
    return 0;
  }
  return (duty_cycle_window_ms * (uint32_t)duty_pct) / 100U;
}

void Dispatcher::updateTxBudget() {
  uint8_t duty_pct = getDutyCyclePercent();
  if (duty_pct == 0 || duty_cycle_window_ms == 0) {
    return;
  }

  uint32_t now = (uint32_t)_ms->getMillis();
  uint32_t elapsed = now - last_budget_update;
  if (elapsed == 0) {
    return;
  }

  last_budget_update = now;
  uint32_t max_budget = getMaxTxBudgetMs();
  if (elapsed >= duty_cycle_window_ms) {  // a whole window refills everything
    tx_budget_ms = max_budget;
    tx_budget_frac = 0;
    return;
  }

  // Hundredths of a ms: the division's remainder carries to the next call.
  uint64_t credit = (uint64_t)elapsed * duty_pct + tx_budget_frac;
  tx_budget_ms += (uint32_t)(credit / 100U);
  tx_budget_frac = (uint8_t)(credit % 100U);
  if (tx_budget_ms >= max_budget) {
    tx_budget_ms = max_budget;
    tx_budget_frac = 0;
  }
}

// ZEPHCORE: no calcRxDelay() (see top of file).

uint32_t Dispatcher::getCADFailRetryDelay() const {
  return 200;
}
uint32_t Dispatcher::getCADFailMaxDuration() const {
  return 4000;   // 4 seconds
}

// ZEPHCORE: LBT starvation window (see onLbtRefused()) and the admin exemption
// from the duty-cycle gate (see txBudgetAllowsSend()).
uint32_t Dispatcher::getTxStarvationDuration() const {
  return 60000;
}

bool Dispatcher::isAdminPacket(const Packet* pkt) {
  uint8_t t = pkt->getPayloadType();
  return t == PAYLOAD_TYPE_REQ || t == PAYLOAD_TYPE_RESPONSE ||
         t == PAYLOAD_TYPE_ANON_REQ || t == PAYLOAD_TYPE_CONTROL;
}

void Dispatcher::loop() {
  // ZEPHCORE: noise-floor sampling, the radio stall watchdog and AGC hygiene run
  // from maintenanceLoop() on their own deadlines, not on every loop() pass.

  if (outbound) {  // waiting for outbound send to be completed
    // ZEPHCORE: read isTxActive() BEFORE isSendComplete(): the radio publishes
    // completion before it drops isTxActive(), so "not active" here guarantees a
    // finished transmit is already latched and collected below.
    bool tx_active = _radio->isTxActive();
    if (_radio->isSendComplete()) {
      // ZEPHCORE: charge the COMPUTED airtime, not the wall-clock send time,
      // which includes blocking LBT and event latency (up to 8x in the field).
      // A foreign frame is its payload alone, with Meshtastic's preamble.
      uint32_t t = outbound->isForeign() ? _radio->getEstForeignAirtimeFor(payloadOnAir(outbound))
                                         : _radio->getEstAirtimeFor(outbound->getRawLength());
      MESH_DEBUG_PRINTLN("TX complete: air=%ums wall=%ums", t, (uint32_t)_ms->getMillis() - outbound_start);
      total_air_time += t;
      if (outbound->isForeign()) foreign_air_time += t;  // ZEPHCORE

      updateTxBudget();

      if (t >= tx_budget_ms) {
        tx_budget_ms = 0;
      } else {
        tx_budget_ms -= t;
      }

      _radio->onSendFinished();
      logTx(outbound, 2 + outbound->getPathByteLen() + payloadOnAir(outbound));
      if (outbound->isForeign()) {
        // ZEPHCORE: not a MeshCore packet; neither counter is its.
      } else if (outbound->isRouteFlood()) {
        n_sent_flood++;
      } else {
        n_sent_direct++;
      }
      releasePacket(outbound);  // return to pool
      outbound = NULL;
      recontend((uint32_t)_ms->getMillis(), true);  // ZEPHCORE
    } else if (!tx_active && millisHasNowPassed(outbound_expiry)) {  // ZEPHCORE: only once the radio has concluded
      MESH_DEBUG_PRINTLN("%s Dispatcher::loop(): WARNING: outbound packed send timed out!", getLogDateTime());

      _radio->onSendFinished();
      logTxFail(outbound, 2 + outbound->getPathByteLen() + outbound->payload_len);

      releasePacket(outbound);  // return to pool
      outbound = NULL;
    } else {
      return;  // can't do any more radio activity until send is complete or timed out
    }
  }

  // ZEPHCORE: no inbound (delayed) queue.
  if (checkRecv()) recontend((uint32_t)_ms->getMillis(), true);  // ZEPHCORE
  checkSend();
  armNextScheduledTx((uint32_t)_ms->getMillis());  // ZEPHCORE
}

// ZEPHCORE: see Dispatcher.h.
void Dispatcher::notifyTxQueued(uint32_t delay_ms) {
  if (!_tx_queued_cb) return;
  uint32_t now = (uint32_t)_ms->getMillis();
  uint32_t at = now + delay_ms;
  if (tx_wake_armed && (int32_t)(tx_wake_at - now) > 0 && (int32_t)(tx_wake_at - at) <= 0) return;
  tx_wake_at = at;
  tx_wake_armed = true;
  _tx_queued_cb(delay_ms, _tx_queued_user_data);
}

// ZEPHCORE: every packet already due draws its wait again, so the nodes that were
// held by the same frame do not all transmit when it ends. After a whole frame a
// foreign one draws again even if not due: Meshtastic counts its window from the last frame.
void Dispatcher::recontend(uint32_t now, bool frame_ended) {
  tx_contended = false;
  int total = _mgr->getOutboundTotal();
  for (int i = 0; i < total; i++) {
    Packet* pkt = _mgr->getOutboundByIdx(i);
    if ((int32_t)(_mgr->getOutboundSchedule(i) - now) <= 0 || (frame_ended && pkt->isForeign())) {
      _mgr->rescheduleOutbound(i, now + getContentionDelay(pkt));
    }
  }
}

// ZEPHCORE: the wake of the soonest packet still in the future.
void Dispatcher::armNextScheduledTx(uint32_t now) {
  bool found = false;
  uint32_t soonest = 0;
  int total = _mgr->getOutboundTotal();
  for (int i = 0; i < total; i++) {
    uint32_t left = _mgr->getOutboundSchedule(i) - now;
    if ((int32_t)left > 0 && (!found || left < soonest)) {
      soonest = left;
      found = true;
    }
  }
  if (found) notifyTxQueued(soonest);
}

// ZEPHCORE: deadline-driven maintenance. The event loop calls
// msUntilNextMaintenance() after every pass and sleeps until the soonest deadline.
void Dispatcher::maintenanceLoop() {
  _radio->triggerNoiseFloorCalibrate(getInterferenceThreshold());

  // Radio stall watchdog (diagnostic only: raises ERR_EVENT_STARTRX_TIMEOUT,
  // surfaced in stats, telemetry, MQTT and the companion status frame). TX
  // counts as active; isTxActive(), never the consuming isSendComplete().
  bool is_active = _radio->isInRecvMode() || _radio->isTxActive();
  if (is_active != prev_isrecv_mode) {
    prev_isrecv_mode = is_active;
    if (!is_active) {
      radio_nonrx_start = (uint32_t)_ms->getMillis();
    }
  }
  if (!is_active && (uint32_t)_ms->getMillis() - radio_nonrx_start > RADIO_STALL_THRESHOLD_MS) {
    _err_flags |= ERR_EVENT_STARTRX_TIMEOUT;
  }

  _radio->cadMaintenance();    // adaptive CAD probing + staircase
  _radio->radioMaintenance();  // AGC unstick + temperature-drift recal (sleeps the chip)

  // Surface CAD offset changes so the role persists them.
  int8_t cad_off = _radio->getCadOffset();
  if (!cad_offset_shadow_valid) {
    cad_offset_shadow = cad_off;
    cad_offset_shadow_valid = true;
  } else if (cad_off != cad_offset_shadow) {
    cad_offset_shadow = cad_off;
    onCadOffsetChanged(cad_off);
  }
}

uint32_t Dispatcher::msUntilNextMaintenance() {
  uint32_t now = (uint32_t)_ms->getMillis();
  uint32_t next = _radio->msUntilNextMaintenance();

  // The stall verdict is a latched bit; once raised its deadline is permanently
  // in the past, so stop reporting it or the loop would spin at its minimum.
  if (!prev_isrecv_mode && !(_err_flags & ERR_EVENT_STARTRX_TIMEOUT)) {
    next = maintenanceSooner(next, maintenanceUntil(now, radio_nonrx_start + RADIO_STALL_THRESHOLD_MS));
  }

  // A transmit's expiry is a deadline too: a driver that gives up on the TX
  // before it leaves loop() held, with nothing else armed for it. loop() only
  // expires outbound once !tx_active, so wake one millisecond past expiry (or
  // immediately if already overdue) only while the radio is no longer active.
  if (outbound && !_radio->isTxActive()) {
    int32_t left = (int32_t)(outbound_expiry - now);
    next = maintenanceSooner(next, left >= 0 ? (uint32_t)left + 1U : 0U);
  }
  return next;
}

bool Dispatcher::tryParsePacket(Packet* pkt, const uint8_t* raw, int len) {
  if (len < 2 || len > MAX_TRANS_UNIT) return false;  // ZEPHCORE: bound the extent before reading
  int i = 0;

  pkt->header = raw[i++];
  if (pkt->getPayloadVer() > PAYLOAD_VER_1) {
    MESH_DEBUG_PRINTLN("%s Dispatcher::checkRecv(): unsupported packet version", getLogDateTime());
    return false;
  }

  if (pkt->hasTransportCodes()) {
    if (len < 6) return false;  // ZEPHCORE: header + two codes + path length
    memcpy(&pkt->transport_codes[0], &raw[i], 2); i += 2;
    memcpy(&pkt->transport_codes[1], &raw[i], 2); i += 2;
  } else {
    pkt->transport_codes[0] = pkt->transport_codes[1] = 0;
  }

  pkt->path_len = raw[i++];
  uint8_t path_mode = pkt->path_len >> 6;  // upper 2 bits (legacy firmware: 00)
  if (path_mode == 3) {   // Reserved for future
    MESH_DEBUG_PRINTLN("%s Dispatcher::checkRecv(): unsupported path mode: 3", getLogDateTime());
    return false;
  }

  uint8_t path_byte_len = (pkt->path_len & 63) * pkt->getPathHashSize();
  if (path_byte_len > MAX_PATH_SIZE || i + path_byte_len > len) {
    MESH_DEBUG_PRINTLN("%s Dispatcher::checkRecv(): partial or corrupt packet received, len=%d", getLogDateTime(), len);
    return false;
  }

  memcpy(pkt->path, &raw[i], path_byte_len); i += path_byte_len;

  pkt->payload_len = len - i;  // payload is remainder
  if (pkt->payload_len > sizeof(pkt->payload)) {
    MESH_DEBUG_PRINTLN("%s Dispatcher::checkRecv(): packet payload too big, payload_len=%d", getLogDateTime(), (uint32_t)pkt->payload_len);
    return false;
  }

  memcpy(pkt->payload, &raw[i], pkt->payload_len);

  return true;  // success
}

bool Dispatcher::checkRecv() {
  // ZEPHCORE: drain the whole RX ring per call. The mesh thread wakes on a
  // k_event bit, and several arrivals coalesce into one wake.
  bool heard = false;
  for (;;) {
    Packet* pkt;
    float score;
    uint32_t air_time;
    {
      uint8_t raw[MAX_TRANS_UNIT+1];
      int len = _radio->recvRaw(raw, MAX_TRANS_UNIT);
      if (len <= 0) {
        break;  // ring empty
      }
      heard = true;
      // ZEPHCORE: a foreign frame is not a MeshCore raw packet: it is not logged as one.
      uint32_t air = _radio->getEstForeignAirtimeFor(len);  // on the air all the same
      foreign_rx_air = air;  // ZEPHCORE
      bool foreign = onRecvForeign(raw, len, _radio->getLastSNR(), _radio->getLastRSSI());
      foreign_rx_air = 0;
      if (foreign) {
        rx_air_time += air;
        foreign_air_time += air;
        continue;
      }
      logRxRaw(_radio->getLastSNR(), _radio->getLastRSSI(), raw, len);

      pkt = _mgr->allocNew();
      if (pkt == NULL) {
        MESH_DEBUG_PRINTLN("%s Dispatcher::checkRecv(): WARNING: received data, no unused packets available!", getLogDateTime());
        break;
      }
      if (tryParsePacket(pkt, raw, len)) {
        pkt->_snr = (int8_t)(_radio->getLastSNR() * 4.0f);
        score = _radio->packetScore(_radio->getLastSNR(), len);
        air_time = _radio->getEstAirtimeFor(len);
        rx_air_time += air_time;
      } else {
        _mgr->free(pkt);  // put back into pool
        continue;
      }
    }
    logRx(pkt, pkt->getRawLength(), score);   // hook for custom logging

    if (pkt->isRouteFlood()) {
      n_recv_flood++;
    } else {
      n_recv_direct++;
    }
    processRecvPacket(pkt);  // ZEPHCORE: always immediately (no score-based RX delay)
  }
  return heard;
}

void Dispatcher::processRecvPacket(Packet* pkt) {
  DispatcherAction action = onRecvPacket(pkt);
  if (action == ACTION_RELEASE) {
    _mgr->free(pkt);
  } else if (action == ACTION_MANUAL_HOLD) {
    // sub-class is wanting to manually hold Packet instance, and call releasePacket() at appropriate time
  } else {   // ACTION_RETRANSMIT*
    uint8_t priority = (action >> 24) - 1;
    uint32_t _delay = action & 0xFFFFFF;

    _mgr->queueOutbound(pkt, priority, futureMillis(_delay));
    if (_delay > 0) notifyTxQueued(_delay);  // ZEPHCORE: wake for the deferred TX
  }
}

// ZEPHCORE: duty-cycle budget gate. Defers while the remaining budget is under
// half an MTU's airtime (as upstream) and schedules the wake for when it will be
// enough. Due admin packets (REQ/RESPONSE/ANON_REQ/CONTROL) are exempt so a node
// that burned its budget stays reachable for management — strictly outside
// EN 300 220, accepted: an unreachable managed node is worse.
bool Dispatcher::txBudgetAllowsSend(uint32_t now) {
  uint8_t duty_pct = getDutyCyclePercent();
  if (duty_pct == 0) return true;

  int total = _mgr->getOutboundTotal();
  for (int i = 0; i < total; i++) {
    Packet* pkt = _mgr->getOutboundByIdx(i);
    if (pkt && (int32_t)(_mgr->getOutboundSchedule(i) - now) <= 0 && isAdminPacket(pkt)) {
      return true;
    }
  }

  uint32_t est_airtime = _radio->getEstAirtimeFor(MAX_TRANS_UNIT);
  uint32_t threshold = est_airtime / MIN_TX_BUDGET_AIRTIME_DIV;
  if (tx_budget_ms >= threshold) return true;

  uint32_t needed = threshold - tx_budget_ms;
  uint32_t delay_ms = (needed * 100U + (uint32_t)duty_pct - 1U) / (uint32_t)duty_pct;
  notifyTxQueued(delay_ms + 1U);
  return false;
}

// ZEPHCORE: the driver refused the transmit. A -EBUSY refusal is a TRUE reading
// of a busy channel: re-queue, never force. Warn every getCADFailMaxDuration();
// after getTxStarvationDuration() of nothing but refusals the detector is judged
// too sensitive and relaxed one step, regardless of cad.auto (persisted via
// onCadOffsetChanged()). Any successful transmit ends the streak. Any other code
// is a driver error: re-queued the same way, but it says nothing about the
// channel, so the LBT bookkeeping (and the threshold) is left alone.
void Dispatcher::onTxRefused(uint32_t now, int reason, int len) {
  uint32_t retry = getContentionDelay(outbound);

  if (reason != -EBUSY) {
    LOG_WRN("checkSend: startSendRaw failed (%d), re-queuing delay=%u", reason, retry);
    logTxFail(outbound, outbound->getRawLength());
    _mgr->queueOutbound(outbound, outbound_priority, futureMillis((int)retry));
    outbound = NULL;
    notifyTxQueued(retry);
    return;
  }

  LOG_INF("checkSend: startSendRaw refused (LBT busy), re-queuing delay=%u", retry);

  if (lbt_busy_start == 0) {
    lbt_busy_start = now;
    lbt_next_warn = now + getCADFailMaxDuration();
  } else {
    uint32_t streak = now - lbt_busy_start;

    if ((int32_t)(now - lbt_next_warn) >= 0) {
      _err_flags |= ERR_EVENT_CAD_TIMEOUT;
      stall_lbt.record(now, streak);
      LOG_WRN("checkSend: LBT has refused TX for %ums (len=%d, noise=%d) — channel busy or CAD too sensitive",
              (unsigned)streak, len, _radio->getNoiseFloor());
      lbt_next_warn = now + getCADFailMaxDuration();
    }
    if (streak > getTxStarvationDuration()) {
      if (_radio->cadRelaxOnTxStarvation()) {
        LOG_ERR("checkSend: TX starved %ums — relaxed CAD one step", (unsigned)streak);
      } else {
        LOG_ERR("checkSend: TX starved %ums — CAD already at its least sensitive step, channel may be genuinely busy",
                (unsigned)streak);
      }
      lbt_busy_start = now;
      lbt_next_warn = now + getCADFailMaxDuration();
    }
  }
  logTxFail(outbound, outbound->getRawLength());
  _mgr->queueOutbound(outbound, outbound_priority, futureMillis((int)retry));
  outbound = NULL;
  notifyTxQueued(retry);
}

void Dispatcher::checkSend() {
  uint32_t now = (uint32_t)_ms->getMillis();

  // ZEPHCORE: a hold ends when its time is reached, on any pass, so a stamp
  // never ages into the wrong half of the 32-bit clock.
  if (tx_hold && (int32_t)(next_tx_time - now) <= 0) tx_hold = false;

  if (_mgr->getOutboundCount(now) == 0) {
    cad_busy_start = 0;
    // ZEPHCORE: only a genuinely EMPTY queue ends an LBT streak — a refusal
    // re-queues 100-200 ms ahead, so "nothing due now" is not "nothing pending".
    if (_mgr->getOutboundTotal() == 0) lbt_busy_start = 0;
    return;
  }

  updateTxBudget();

  if (!txBudgetAllowsSend(now)) return;  // ZEPHCORE: percentage budget, admin exempt

  // ZEPHCORE: also defer while the radio is not command-ready, and apply the
  // retry timer only to a busy channel (upstream checks it first).
  bool is_receiving = _radio->isReceiving();
  bool is_radio_ready = _radio->isRadioReady();
  if (is_receiving || !is_radio_ready) {
    // Only a busy channel makes a due packet draw again: a chip in its RX
    // duty-cycle sleep keeps its turn, and one already held stays held.
    if (is_receiving) tx_contended = true;
    if (tx_hold && !millisHasNowPassed(next_tx_time)) {
      notifyTxQueued(next_tx_time - now + 1);
      return;
    }
    if (cad_busy_start == 0) {
      cad_busy_start = now;   // record when CAD busy state started
    }

    if (now - cad_busy_start > getCADFailMaxDuration()) {
      _err_flags |= ERR_EVENT_CAD_TIMEOUT;
      stall_rx.record(now, now - cad_busy_start);  // ZEPHCORE

      LOG_ERR("checkSend: CAD timeout exceeded (isReceiving=%d, isRadioReady=%d, inRecvMode=%d, rssi=%.1f, snr=%.1f, noise=%d, rx_ok=%u, rx_err=%u)",
              (int)is_receiving, (int)is_radio_ready, (int)_radio->isInRecvMode(),
              (double)_radio->getLastRSSI(), (double)_radio->getLastSNR(), _radio->getNoiseFloor(),
              (unsigned)_radio->getPacketsRecv(), (unsigned)_radio->getPacketsRecvErrors());
      // channel activity has gone on too long... (Radio might be in a bad state)
      // force the pending transmit below...
      _radio->recoverRxState();  // ZEPHCORE: walk the chip REST -> fresh RX first
      tx_contended = false;
    } else {
      uint32_t retry = getCADFailRetryDelay();
      holdTxUntil(futureMillis(retry));
      notifyTxQueued(retry + 1);  // ZEPHCORE: schedule the wake
      return;
    }
  }
  cad_busy_start = 0;  // reset busy state

  // ZEPHCORE: the channel just came free: draw again instead of transmitting now.
  if (tx_contended) {
    recontend(now, false);
    if (_mgr->getOutboundCount(now) == 0) return;
  }

  outbound_priority = _mgr->peekNextOutboundPriority(now);  // ZEPHCORE: kept for a re-queue
  outbound = _mgr->getNextOutbound(now);
  if (outbound) {
    int len = 0;
    uint8_t raw[MAX_TRANS_UNIT];

    raw[len++] = outbound->header;
    if (outbound->hasTransportCodes()) {
      memcpy(&raw[len], &outbound->transport_codes[0], 2); len += 2;
      memcpy(&raw[len], &outbound->transport_codes[1], 2); len += 2;
    }
    raw[len++] = outbound->path_len;
    len += Packet::writePath(&raw[len], outbound->path, outbound->path_len);
    if (outbound->isForeign()) len = 0;  // ZEPHCORE: a foreign frame is its payload alone

    if (len + payloadOnAir(outbound) > MAX_TRANS_UNIT) {
      MESH_DEBUG_PRINTLN("%s Dispatcher::checkSend(): FATAL: Invalid packet queued... too long, len=%d", getLogDateTime(), len + payloadOnAir(outbound));
      releasePacket(outbound);  // ZEPHCORE: frees a foreign tail too
      outbound = NULL;
    } else {
      memcpy(&raw[len], outbound->payload, outbound->payload_len); len += outbound->payload_len;
      if (outbound->isForeign() && outbound->transport_codes[0] > 0) {  // ZEPHCORE: the tail of a long foreign frame
        memcpy(&raw[len], _foreign_tail.data(outbound->transport_codes[1]), outbound->transport_codes[0]);
        len += outbound->transport_codes[0];
      }

      // ZEPHCORE: a foreign frame is timed with its own preamble, as its airtime is charged.
      uint32_t max_airtime = (outbound->isForeign() ? _radio->getEstForeignAirtimeFor(len)
                                                    : _radio->getEstAirtimeFor(len))*3/2;
      if (max_airtime < 300) max_airtime = 300;  // ZEPHCORE: IRQ/work-queue latency must not clip short packets
      outbound_start = now;

      // ZEPHCORE: final gate, closing the gap since the checks above. Also
      // covers a radio that published its completion but is still re-arming RX.
      if (_radio->isReceiving() || !_radio->isRadioReady() || _radio->isTxActive()) {
        uint32_t retry = getContentionDelay(outbound);
        _mgr->queueOutbound(outbound, outbound_priority, futureMillis((int)retry));
        outbound = NULL;
        notifyTxQueued(retry);
        return;
      }

      _radio->setNextTxForeign(outbound->isForeign());  // ZEPHCORE
      bool success = _radio->startSendRaw(raw, len);
      if (!success) {
        // ZEPHCORE: re-queue (upstream drops the packet), and only a busy
        // channel is written down as one.
        onTxRefused(now, _radio->txStartRefusal(), len);
        return;
      }
      outbound_expiry = futureMillis(max_airtime);
      cad_busy_start = 0;  // ZEPHCORE: a transmit got out, so any refusal streak is over
      lbt_busy_start = 0;
    }
  }
}

Packet* Dispatcher::obtainNewPacket() {
  auto pkt = _mgr->allocNew();  // TODO: zero out all fields
  if (pkt == NULL) {
    _err_flags |= ERR_EVENT_FULL;
  } else {
    pkt->payload_len = pkt->path_len = 0;
    pkt->_snr = 0;
  }
  return pkt;
}

void Dispatcher::releasePacket(Packet* packet) {
  if (packet->isForeign() && packet->transport_codes[0] > 0) {  // ZEPHCORE: the tail slot goes back with it
    _foreign_tail.give(packet->transport_codes[1]);
    packet->transport_codes[0] = 0;
  }
  _mgr->free(packet);
}

void Dispatcher::sendPacket(Packet* packet, uint8_t priority, uint32_t delay_millis) {
  if (!Packet::isValidPathLen(packet->path_len) || packet->payload_len > MAX_PACKET_PAYLOAD) {
    MESH_DEBUG_PRINTLN("%s Dispatcher::sendPacket(): ERROR: invalid packet... path_len=%d, payload_len=%d", getLogDateTime(), (uint32_t) packet->path_len, (uint32_t) packet->payload_len);
    _mgr->free(packet);
  } else {
    _mgr->queueOutbound(packet, priority, futureMillis(delay_millis));
    // ZEPHCORE: wake the loop even for delay 0: its next wake was computed before this
    // packet was queued, so it must look at the queue again.
    notifyTxQueued(delay_millis);
  }
}

// ZEPHCORE: a foreign frame rides the normal queue, so it gets LBT, the duty-cycle
// budget and the TX thread like any packet; only the radio sync word differs.
bool Dispatcher::sendForeign(const uint8_t* frame, int len, uint8_t priority, uint32_t delay_millis,
                             uint8_t tx_window, int8_t snr_x4) {
  if (len <= 0 || len > ForeignTail::MAX_FRAME || !_radio->supportsForeign()) return false;
  int head = len < MAX_PACKET_PAYLOAD ? len : MAX_PACKET_PAYLOAD;
  int tail = len - head;
  int slot = tail > 0 ? _foreign_tail.take(frame + head, tail) : 0;
  if (slot < 0) return false;
  Packet* pkt = obtainNewPacket();
  if (pkt == NULL) {
    if (tail > 0) _foreign_tail.give(slot);
    return false;
  }
  pkt->header = Packet::FOREIGN_HEADER;
  pkt->path_len = 0;
  pkt->payload_len = (uint16_t)head;
  pkt->transport_codes[0] = (uint16_t)tail;   // a foreign packet has no transport codes: they hold the tail
  pkt->transport_codes[1] = (uint16_t)slot;
  pkt->tx_window = tx_window;
  pkt->_snr = snr_x4;
  memcpy(pkt->payload, frame, head);
  sendPacket(pkt, priority, delay_millis);
  return true;
}

// ZEPHCORE: how many foreign frames wait in the outbound queue.
int Dispatcher::getForeignQueued() const {
  int n = 0, total = _mgr->getOutboundTotal();
  for (int i = 0; i < total; i++) {
    Packet* pkt = _mgr->getOutboundByIdx(i);
    if (pkt && pkt->isForeign()) n++;
  }
  return n;
}

// Utility function -- handles the case where millis() wraps around back to zero
//   2's complement arithmetic will handle any unsigned subtraction up to HALF the word size (32-bits in this case)
bool Dispatcher::millisHasNowPassed(uint32_t timestamp) const {
  return (int32_t)((uint32_t)_ms->getMillis() - timestamp) > 0;
}

uint32_t Dispatcher::futureMillis(int millis_from_now) const {
  return (uint32_t)_ms->getMillis() + millis_from_now;
}

}
