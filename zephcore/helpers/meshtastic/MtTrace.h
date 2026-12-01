/*
 * SPDX-License-Identifier: MIT
 * Our own traceroute, as Meshtastic's TraceRouteModule::startTraceRoute runs one: when the next
 * may start, which answer is ours, and the route as "get z.mt.trace" shows it. Pure code, host tested.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include "MtWire.h"

namespace mt {

/* One traceroute at a time: the next starts 30 s after the last (cooldownMs), and replaces it
 * whether or not it was answered. The answer of the last one is kept. now_ms may wrap. */
class TraceRun {
public:
	static constexpr uint32_t kCooldownMs = 30u * 1000u;
	/* Room for the longest route, 8 hops out and 8 back. */
	static constexpr size_t kMaxText = 400;

	/* Milliseconds until the next may start, 0 when it may now. */
	uint32_t waitMs(uint32_t now_ms) const;
	void started(uint32_t node, uint32_t id, uint32_t now_ms);
	/* An answer from the node of the last traceroute, to its id, is kept; false for any other. */
	bool answered(uint32_t from, uint32_t request_id, const RouteDiscovery &route, uint32_t now_ms);
	/* "> none", "> !c99a6ef5 waiting 4s", "> !c99a6ef5 no answer" once the cooldown has passed, or
	 * the route out and, on its own line, back, with the SNR of each hop:
	 * "> !c99a6ef5 in 3s: me > !b2b2b2b2 6.2dB > !c99a6ef5 -3.5dB\n!c99a6ef5 > ? ?dB > me 4.0dB".
	 * A hop nobody named is "?", an SNR not known "?dB". Cut at cap, ending in "..." when cut. */
	void format(char *out, size_t cap, uint32_t now_ms) const;

private:
	uint32_t _node = 0;
	uint32_t _id = 0;
	uint32_t _at_ms = 0;
	uint32_t _took_ms = 0;
	bool _done = false;
	RouteDiscovery _route = {};
};

} /* namespace mt */
