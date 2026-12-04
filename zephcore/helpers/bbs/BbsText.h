/*
 * SPDX-License-Identifier: MIT
 * BbsText - parsing and field helpers shared by the BBS engine and the repeater CLI.
 */

#pragma once

#include <ctype.h>
#include <stdint.h>

namespace bbs {

/* Decimal digits only, no sign or trailing text, no overflow. */
inline bool parseU32(const char* s, uint32_t& out)
{
	if (!s || !isdigit((unsigned char)*s)) return false;
	uint32_t v = 0;
	while (*s && isdigit((unsigned char)*s)) {
		uint32_t d = (uint32_t)(*s - '0');
		if (v > (0xFFFFFFFFu - d) / 10u) return false;
		v = v * 10u + d;
		s++;
	}
	if (*s != '\0') return false;
	out = v;
	return true;
}

/* Board and bulletin ids are 1..255; anything else names none. */
inline bool toId8(uint32_t v, uint8_t& out)
{
	if (v < 1 || v > 255) return false;
	out = (uint8_t)v;
	return true;
}

inline bool parseId8(const char* s, uint8_t& out)
{
	uint32_t v = 0;
	return parseU32(s, v) && toId8(v, out);
}

}  // namespace bbs
