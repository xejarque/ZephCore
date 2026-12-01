#pragma once

#include <mesh/MeshCore.h>
#include <mesh/Identity.h>
#include <mesh/Packet.h>
#include <mesh/Utils.h>
#include <mesh/Maintenance.h>  // ZEPHCORE: deadline-driven maintenance
#include <mesh/TxStall.h>  // ZEPHCORE: per-cause TX stalls
#include <mesh/ForeignTail.h>  // ZEPHCORE: tail of a foreign frame longer than a Packet
#include <errno.h>  // ZEPHCORE: txStartRefusal() returns negated errno
#include <string.h>

namespace mesh {

/**
 * \brief  Abstraction of local/volatile clock with Millisecond granularity.
*/
class MillisecondClock {
public:
  virtual unsigned long getMillis() = 0;
};

/**
 * \brief  Abstraction of this device's packet radio.
*/
class Radio {
public:
  virtual void begin() { }

  /**
   * \brief  polls for incoming raw packet.
   * \param  bytes  destination to store incoming raw packet.
   * \param  sz   maximum packet size allowed.
   * \returns 0 if no incoming data, otherwise length of complete packet received.
  */
  virtual int recvRaw(uint8_t* bytes, int sz) = 0;

  /**
   * \returns  estimated transmit air-time needed for packet of 'len_bytes', in milliseconds.
  */
  virtual uint32_t getEstAirtimeFor(int len_bytes) = 0;
  // ZEPHCORE: the same for a Meshtastic frame, which carries its own preamble length.
  virtual uint32_t getEstForeignAirtimeFor(int len_bytes) { return getEstAirtimeFor(len_bytes); }
  // ZEPHCORE: the spreading factor and bandwidth (kHz x10) in use now, a tempradio override included.
  virtual uint8_t getActiveSpreadingFactor() const { return 0; }
  virtual uint16_t getActiveBandwidthKHzX10() const { return 0; }

  virtual float packetScore(float snr, int packet_len) = 0;

  /**
   * \brief  starts the raw packet send. (no wait)
   * \param  bytes   the raw packet data
   * \param  len  the length in bytes
   * \returns true if successfully started
  */
  virtual bool startSendRaw(const uint8_t* bytes, int len) = 0;

  /**
   * \brief  ZEPHCORE: why the last startSendRaw() returned false.
   * \returns -EBUSY when a busy channel refused it (the driver's LBT), another
   *          negative code when the transmit failed for a reason that says
   *          nothing about the channel. A radio that reports no reason keeps
   *          upstream's meaning, where every refusal was contention.
  */
  virtual int txStartRefusal() const { return -EBUSY; }

  /**
   * \brief  ZEPHCORE: selects the protocol of the next startSendRaw() (true: Meshtastic).
   *         Radios that cannot send a second sync word ignore it.
  */
  virtual void setNextTxForeign(bool foreign) { }

  /**
   * \brief  ZEPHCORE: whether the receiver also takes Meshtastic frames (true) or listens
   *         with MeshCore's sync word alone (false, the default).
   *         Radios that cannot send a second sync word ignore it.
  */
  virtual void setMtListen(bool on) { }

  /**
   * \brief  ZEPHCORE: whether this radio can take and send a second sync word. Without it a
   *         foreign frame would go out on MeshCore's sync word, so none is queued.
  */
  virtual bool supportsForeign() const { return false; }

  /**
   * \returns true if the previous 'startSendRaw()' completed successfully.
   * ZEPHCORE: one-shot — returns true exactly once per completed transmit and
   * consumes that completion (like RadioLibWrapper). Never use it as a state
   * query; use isTxActive() for that.
  */
  virtual bool isSendComplete() = 0;

  // ZEPHCORE: non-consuming "a transmit is in flight" query.
  virtual bool isTxActive() const { return false; }

  /**
   * \brief  a hook for doing any necessary clean up after transmit.
  */
  virtual void onSendFinished() = 0;

  // ZEPHCORE: no loop() -- the Dispatcher never polls the radio; periodic radio
  // work is deadline-driven through msUntilNextMaintenance()/radioMaintenance().

  virtual int getNoiseFloor() const { return 0; }

  virtual void triggerNoiseFloorCalibrate(int threshold) { }

  // ZEPHCORE: no setCADEnabled() (CAD is always LBT inside the driver) and no
  // resetAGC() (the AGC unstick is part of radioMaintenance()). Left out so a
  // port calling them fails to compile instead of silently doing nothing.

  virtual bool isInRecvMode() const = 0;

  /**
   * \returns  true if the radio is currently mid-receive of a packet.
  */
  virtual bool isReceiving() { return false; }

  virtual float getLastRSSI() const { return 0; }
  virtual float getLastSNR() const { return 0; }

  // ZEPHCORE: radio extensions used by the Dispatcher and the roles.

  // Radio not command-ready (e.g. BUSY high); the Dispatcher defers TX.
  virtual bool isRadioReady() { return true; }

  // Reset the radio into a known good RX state: called on CAD timeout, when
  // isReceiving() stayed true past getCADFailMaxDuration(). Radios that can
  // stall walk the chip cancel -> REST -> fresh RX, clearing IRQs and latches.
  virtual void recoverRxState() { }

  // Adaptive CAD (LBT detPeak calibration). stored_base is the family base
  // detPeak `offset` was learned against (0 = none recorded); when it differs
  // from the driver's current base the offset is re-anchored so the ABSOLUTE
  // detPeak is preserved. Read getCadOffset()/cadBasePeak() back to persist.
  virtual void setCadParams(bool auto_enabled, int8_t offset, uint16_t probe_interval_s,
                            uint8_t busycap_pct, uint8_t stored_base = 0) { }
  // Family base detPeak in force; 0 = no adaptive CAD, nothing to store.
  virtual uint8_t cadBasePeak() { return 0; }
  // One CAD calibrator tick: maybe probe, update stats, maybe step (auto mode).
  virtual void cadMaintenance() { }
  virtual int8_t getCadOffset() const { return 0; }
  virtual void resetCadStats() { }
  // Last-resort unmute after getTxStarvationDuration() of LBT refusals: one
  // step less sensitive, regardless of cad.auto. False = already at the least
  // sensitive step (channel genuinely busy, or the radio is broken).
  virtual bool cadRelaxOnTxStarvation() { return false; }
  // Human-readable status blocks; return chars written (0 = unsupported).
  virtual int formatCadStatus(char* buf, int cap) { return 0; }
  virtual int formatFreqErrorStatus(char* buf, int cap) { return 0; }

  // Receiver hygiene (deaf-aware AGC unstick, temperature-drift recal). Both
  // sleep the radio, so called only from the maintenance tick.
  virtual void radioMaintenance() { }
  // Milliseconds until this radio's periodic work next needs a call, or
  // MAINTENANCE_IDLE when nothing is pending.
  virtual uint32_t msUntilNextMaintenance() { return MAINTENANCE_IDLE; }

  virtual uint32_t getPacketsRecv() const { return 0; }
  virtual uint32_t getPacketsSent() const { return 0; }
  virtual uint32_t getPacketsRecvErrors() const { return 0; }
};

/**
 * \brief  An abstraction for managing instances of Packets (eg. in a static pool),
 *        and for managing the outbound packet queue.
*/
class PacketManager {
public:
  virtual Packet* allocNew() = 0;
  virtual void free(Packet* packet) = 0;

  virtual void queueOutbound(Packet* packet, uint8_t priority, uint32_t scheduled_for) = 0;
  virtual Packet* getNextOutbound(uint32_t now) = 0;    // by priority
  virtual int getOutboundCount(uint32_t now) const = 0;
  virtual int getOutboundTotal() const = 0;
  virtual int getFreeCount() const = 0;
  virtual Packet* getOutboundByIdx(int i) = 0;
  virtual Packet* removeOutboundByIdx(int i) = 0;
  // ZEPHCORE: no inbound queue (queueInbound/getNextInbound) — received packets
  // are processed immediately; the adaptive contention window replaces upstream's
  // score-based RX delay. Instead, schedule access for reactive backoff:
  virtual uint32_t getOutboundSchedule(int i) const = 0;
  virtual bool rescheduleOutbound(int i, uint32_t new_scheduled_for) = 0;
  virtual uint8_t peekNextOutboundPriority(uint32_t now) const = 0;
};

// ZEPHCORE: event-loop hooks. The mesh thread sleeps in k_event_wait(); these
// let the Dispatcher ask for a wake instead of being polled.
// Pending TX: schedule a wake in delay_ms.
typedef void (*tx_queued_callback_t)(uint32_t delay_ms, void* user_data);
// Run loop() at the next opportunity (off-main code that set state loop() drains).
typedef void (*wake_callback_t)(void* user_data);

typedef uint32_t  DispatcherAction;

#define ACTION_RELEASE           (0)
#define ACTION_MANUAL_HOLD       (1)
#define ACTION_RETRANSMIT(pri)   (((uint32_t)1 + (pri))<<24)
#define ACTION_RETRANSMIT_DELAYED(pri, _delay)  ((((uint32_t)1 + (pri))<<24) | (_delay))

#define ERR_EVENT_FULL              (1 << 0)
#define ERR_EVENT_CAD_TIMEOUT       (1 << 1)
#define ERR_EVENT_STARTRX_TIMEOUT   (1 << 2)

// ZEPHCORE: radio considered stalled after this long neither receiving nor sending.
#define RADIO_STALL_THRESHOLD_MS    8000

/**
 * \brief  The low-level task that manages detecting incoming Packets, and the queueing
 *      and scheduling of outbound Packets.
 * ZEPHCORE: times are uint32_t, not unsigned long — unsigned long is 64 bits on
 * the native_sim/native/64 build, which would change the wrap arithmetic.
*/
class Dispatcher {
  Packet* outbound;  // current outbound packet
  uint32_t outbound_expiry, outbound_start, total_air_time, rx_air_time;
  uint32_t foreign_air_time;  // ZEPHCORE: of the foreign frames heard and sent, counted in both totals too
  uint32_t foreign_rx_air;    // ZEPHCORE: of the frame onRecvForeign() is handling, 0 outside it
  uint32_t next_tx_time;  // ZEPHCORE: only holdTxUntil() writes this after begin();
                          // a direct write skips tx_hold and the hold silently does nothing
  uint32_t cad_busy_start;
  uint32_t radio_nonrx_start;
  bool  prev_isrecv_mode;
  uint32_t n_sent_flood, n_sent_direct;
  uint32_t n_recv_flood, n_recv_direct;
  uint32_t tx_budget_ms;
  uint8_t tx_budget_frac;  // ZEPHCORE: refill remainder, hundredths of a ms
  uint32_t last_budget_update;
  uint32_t duty_cycle_window_ms;

  // ZEPHCORE: state for LBT refusal escalation, adaptive CAD persistence and
  // the event-loop callbacks (see Dispatcher.cpp).
  uint8_t outbound_priority;
  uint32_t lbt_busy_start;
  uint32_t lbt_next_warn;
  TxStall stall_lbt, stall_rx;  // ZEPHCORE: what ERR_EVENT_CAD_TIMEOUT stands for
  int8_t cad_offset_shadow;
  bool cad_offset_shadow_valid;
  tx_queued_callback_t _tx_queued_cb;
  void* _tx_queued_user_data;
  wake_callback_t _wake_cb;
  void* _wake_user_data;
  uint32_t tx_wake_at;  // ZEPHCORE: when the armed TX wake fires
  bool tx_wake_armed;
  bool tx_contended;    // ZEPHCORE: a due packet found the channel busy
  bool tx_hold;         // ZEPHCORE: next_tx_time is a live hold (a stale stamp must not hold)
  ForeignTail _foreign_tail;  // ZEPHCORE: bytes of a foreign frame past MAX_PACKET_PAYLOAD

  void processRecvPacket(Packet* pkt);
  void updateTxBudget();

protected:
  Radio* _radio;
  MillisecondClock* _ms;
  PacketManager* _mgr;
  uint16_t _err_flags;

  Dispatcher(Radio& radio, MillisecondClock& ms, PacketManager& mgr);  // ZEPHCORE: in Dispatcher.cpp

  virtual DispatcherAction onRecvPacket(Packet* pkt) = 0;

  virtual void logRxRaw(float snr, float rssi, const uint8_t raw[], int len) { }   // custom hook

  // ZEPHCORE: offers a received frame to a second protocol before it is parsed as
  // MeshCore. Returns true when the frame was consumed.
  virtual bool onRecvForeign(const uint8_t raw[], int len, float snr, float rssi) { return false; }

  virtual void logRx(Packet* packet, int len, float score) { }   // hooks for custom logging
  virtual void logTx(Packet* packet, int len) { }
  virtual void logTxFail(Packet* packet, int len) { }
  virtual const char* getLogDateTime() { return ""; }

  virtual uint32_t getCADFailRetryDelay() const;
  virtual uint32_t getCADFailMaxDuration() const;
  // ZEPHCORE: how long a packet whose turn met a busy channel waits once it is free.
  virtual uint32_t getContentionDelay(const Packet* packet) { return getCADFailRetryDelay(); }
  virtual int getInterferenceThreshold() const { return 0; }    // disabled by default
  virtual uint32_t getDutyCycleWindowMs() const { return 3600000; }

  // ZEPHCORE: duty cycle as a percentage (upstream: getAirtimeBudgetFactor);
  // admin packets are exempt from the budget gate.
  virtual uint8_t getDutyCyclePercent() const;
  static bool isAdminPacket(const Packet* pkt);
  // How long the driver's LBT may refuse every transmit before we conclude the
  // detector is too sensitive and relax it one step (see checkSend()).
  virtual uint32_t getTxStarvationDuration() const;
  // Adaptive CAD moved the operating detPeak offset; subclasses persist it.
  virtual void onCadOffsetChanged(int8_t offset) { }
  // ZEPHCORE: asks for a wake in delay_ms. The callback holds one timer, so a later
  // request never moves the wake that is already armed sooner.
  void notifyTxQueued(uint32_t delay_ms);

public:
  void begin();
  void loop();

  // ZEPHCORE: deadline-driven maintenance. msUntilNextMaintenance() is cheap
  // and side-effect free; the event loop calls it after every pass to size its
  // next sleep. Subclasses with their own timed work fold their deadlines in.
  void maintenanceLoop();
  virtual uint32_t msUntilNextMaintenance();

  Packet* obtainNewPacket();
  void releasePacket(Packet* packet);
  void sendPacket(Packet* packet, uint8_t priority, uint32_t delay_millis=0);
  // ZEPHCORE: queues a complete on-air frame of another protocol (len <= MAX_TRANS_UNIT; past
  // MAX_PACKET_PAYLOAD it needs a free ForeignTail slot).
  // tx_window and snr_x4 are what it draws its next wait from.
  bool sendForeign(const uint8_t* frame, int len, uint8_t priority, uint32_t delay_millis=0,
                   uint8_t tx_window=0, int8_t snr_x4=0);
  // ZEPHCORE: foreign frames waiting in the outbound queue.
  int getForeignQueued() const;
  // ZEPHCORE: bytes the packet puts on the air as a payload: the foreign frame in full, the payload otherwise.
  static int payloadOnAir(const Packet* pkt) { return pkt->payload_len + (pkt->isForeign() ? pkt->transport_codes[0] : 0); }
  // ZEPHCORE: airtime of the foreign frames heard and sent.
  uint32_t getForeignAirTime() const { return foreign_air_time; }
  // ZEPHCORE: airtime of the frame onRecvForeign() is handling, added to the totals once it returns true.
  uint32_t getHeardForeignAirTime() const { return foreign_rx_air; }

  uint32_t getTotalAirTime() const { return total_air_time; }
  uint32_t getReceiveAirTime() const {return rx_air_time; }
  uint32_t getRemainingTxBudget() const { return tx_budget_ms; }
  uint32_t getNumSentFlood() const { return n_sent_flood; }
  uint32_t getNumSentDirect() const { return n_sent_direct; }
  uint32_t getNumRecvFlood() const { return n_recv_flood; }
  uint32_t getNumRecvDirect() const { return n_recv_direct; }
  void resetStats() {
    n_sent_flood = n_sent_direct = n_recv_flood = n_recv_direct = 0;
    _err_flags = 0;
    stall_lbt = stall_rx = TxStall();  // ZEPHCORE
  }

  // ZEPHCORE: error flags and event-loop callbacks.
  uint16_t getErrFlags() const { return _err_flags; }
  // ZEPHCORE: the packet the radio is sending now, NULL when none.
  const Packet* getOutboundInFlight() const { return outbound; }
  int formatTxStalls(char* buf, int cap) const {
    return mesh::formatTxStalls(buf, cap, stall_lbt, stall_rx, (uint32_t)_ms->getMillis());
  }
  void setTxQueuedCallback(tx_queued_callback_t cb, void* user_data) {
    _tx_queued_cb = cb;
    _tx_queued_user_data = user_data;
  }
  void setWakeCallback(wake_callback_t cb, void* user_data) {
    _wake_cb = cb;
    _wake_user_data = user_data;
  }
  // Safe from any thread: the callback only posts an event.
  void notifyWake() {
    if (_wake_cb) _wake_cb(_wake_user_data);
  }

  // helper methods
  bool millisHasNowPassed(uint32_t timestamp) const;
  uint32_t futureMillis(int millis_from_now) const;

  bool tryParsePacket(Packet* pkt, const uint8_t* raw, int len);

private:
  // ZEPHCORE: percentage budget and checkSend() helpers (duty-cycle gate, LBT
  // refusal escalation).
  uint32_t getMaxTxBudgetMs() const;
  bool txBudgetAllowsSend(uint32_t now);
  void onTxRefused(uint32_t now, int reason, int len);
  void armNextScheduledTx(uint32_t now);
  void recontend(uint32_t now, bool frame_ended);
  // ZEPHCORE: hold every transmit until t. The only writer of next_tx_time after begin().
  void holdTxUntil(uint32_t t) { next_tx_time = t; tx_hold = true; }
  bool checkRecv();  // ZEPHCORE: true when a frame was heard
  void checkSend();
};

}
