/*
 * SPDX-License-Identifier: MIT
 * See MtTrace.h.
 */

#include "MtTrace.h"

#include <stdio.h>
#include <string.h>

namespace mt {

namespace {

/* Text appended to out, never past cap. */
class Line {
public:
	Line(char *out, size_t cap) : _out(out), _cap(cap) { _out[0] = '\0'; }

	/* A cut line ends in "...". */
	~Line()
	{
		if (_n >= _cap && _cap > 3) {
			memcpy(_out + _cap - 4, "...", 4);
		}
	}

	template <typename... Args> void put(const char *fmt, Args... args)
	{
		if (_n >= _cap) {
			return;
		}
		const int k = snprintf(_out + _n, _cap - _n, fmt, args...);

		_n = k < 0 ? _cap : _n + (size_t)k;
	}

	void node(uint32_t n)
	{
		if (n == kBroadcast) {
			put("?");
		} else {
			put("!%08x", (unsigned)n);
		}
	}

	/* The SNR at index i of a list of count, dB with one decimal. */
	void snr(const int8_t *list, uint8_t count, uint8_t i)
	{
		if (i >= count || list[i] == kUnknownSnr) {
			put(" ?dB");
			return;
		}
		const int tenths = list[i] * 10 / 4;
		const int mag = tenths < 0 ? -tenths : tenths;

		put(" %s%d.%ddB", tenths < 0 ? "-" : "", mag / 10, mag % 10);
	}

private:
	char *_out;
	size_t _cap;
	size_t _n = 0;
};

} /* namespace */

uint32_t TraceRun::waitMs(uint32_t now_ms) const
{
	const uint32_t since = now_ms - _at_ms;

	return _node == 0 || since >= kCooldownMs ? 0 : kCooldownMs - since;
}

void TraceRun::started(uint32_t node, uint32_t id, uint32_t now_ms)
{
	_node = node;
	_id = id;
	_at_ms = now_ms;
	_done = false;
}

bool TraceRun::answered(uint32_t from, uint32_t request_id, const RouteDiscovery &route, uint32_t now_ms)
{
	if (_node == 0 || _done || from != _node || request_id != _id) {
		return false;
	}
	_route = route;
	_took_ms = now_ms - _at_ms;
	_done = true;
	return true;
}

void TraceRun::format(char *out, size_t cap, uint32_t now_ms) const
{
	Line l(out, cap);

	if (_node == 0) {
		l.put("> none");
		return;
	}
	l.put("> ");
	l.node(_node);
	if (!_done) {
		if (waitMs(now_ms) == 0) {
			l.put(" no answer");
		} else {
			l.put(" waiting %us", (unsigned)((now_ms - _at_ms) / 1000u));
		}
		return;
	}
	const RouteDiscovery &r = _route;

	l.put(" in %us: me", (unsigned)(_took_ms / 1000u));
	for (uint8_t i = 0; i < r.route_count; i++) {
		l.put(" > ");
		l.node(r.route[i]);
		l.snr(r.snr_towards, r.snr_towards_count, i);
	}
	l.put(" > ");
	l.node(_node);
	l.snr(r.snr_towards, r.snr_towards_count, r.route_count);
	l.put("\n");
	l.node(_node);
	for (uint8_t i = 0; i < r.route_back_count; i++) {
		l.put(" > ");
		l.node(r.route_back[i]);
		l.snr(r.snr_back, r.snr_back_count, i);
	}
	l.put(" > me");
	l.snr(r.snr_back, r.snr_back_count, r.route_back_count);
}

} /* namespace mt */
