/*
 * SPDX-License-Identifier: MIT
 * Zephtacore decisions that need no hardware, kept apart so they can be tested
 * on the host: when marking a favourite asks a node for its NodeInfo.
 */

#pragma once

#include <stdint.h>
#include "MtWire.h"

namespace mt {

/* Marking a contact as favourite asks the node once, and only when something
 * is missing: its name or its public key. */
inline bool favouriteAsksNodeInfo(bool was_favourite, bool is_favourite, bool has_name,
				  bool has_key)
{
	return !was_favourite && is_favourite && !(has_name && has_key);
}

/* A Meshtastic node becomes a contact only when its NodeInfo arrived complete:
 * a name and the public key a direct message needs. A Position or a text from a
 * node not heard before leaves its slot free; the NodeInfo comes later. */
inline bool createsContact(bool has_name, bool has_key)
{
	return has_name && has_key;
}

/* A one-shot deadline in milliseconds that may wrap: the NodeInfo and the
 * telemetry we send now and then. */
class Timer {
public:
	void arm(uint32_t now_ms, uint32_t delay_ms)
	{
		_at = now_ms + delay_ms;
		_on = true;
	}
	void stop() { _on = false; }
	/* The next round after one that came due: another period when on, else stopped. */
	void rearm(uint32_t now_ms, bool on, uint32_t period_s)
	{
		if (on && period_s) {
			arm(now_ms, period_s * 1000u);
		} else {
			stop();
		}
	}
	bool armed() const { return _on; }
	uint32_t at() const { return _at; }
	bool due(uint32_t now_ms) const { return _on && (int32_t)(now_ms - _at) >= 0; }

private:
	uint32_t _at = 0;
	bool _on = false;
};

/* Least time between two answers to a position request (PositionModule::allocReply): a
 * request within it gets nothing. now_ms may wrap. */
class PositionReplyGate {
public:
	static constexpr uint32_t kGapMs = 3u * 60u * 1000u;

	bool clear(uint32_t now_ms) const { return !_sent || now_ms - _sent_ms >= kGapMs; }
	void sent(uint32_t now_ms)
	{
		_sent_ms = now_ms;
		_sent = true;
	}

private:
	uint32_t _sent_ms = 0;
	bool _sent = false;
};

/* Which relay modes repeat a frame: Essential in essential and all, Other in all only. */
enum class RelayClass : uint8_t { Essential, Other };

/* Traffic a mesh cannot do without is repeated in every mode but off: text and
 * direct messages, their ACKs, NodeInfo, traceroute and position, so nodes show
 * on the map. portnum 0 is a frame we could not open (another network's channel). */
inline RelayClass relayClassOf(uint32_t portnum)
{
	switch (portnum) {
	case PORT_TEXT:
	case PORT_ROUTING:
	case PORT_NODEINFO:
	case PORT_TRACEROUTE:
	case PORT_POSITION:
		return RelayClass::Essential;
	default:
		return RelayClass::Other;
	}
}

/* Whether a repeat is queued: essential repeats everything but Other, all repeats it too. */
inline bool repeatsInMode(bool relay_all, RelayClass cls)
{
	return relay_all || cls != RelayClass::Other;
}

} /* namespace mt */
