/*
 * SPDX-License-Identifier: MIT
 * Which contact leaves a full contact table for a new one (ADR 0031).
 * Pure code, host tested.
 */

#pragma once

#include <stdint.h>

#include "AdvertDataHelpers.h"
#include "ContactInfo.h"

namespace contact_eviction {

/* A MeshCore contact not heard for this long makes room even with overwrite off. */
constexpr uint32_t kDeadSecs = 3u * 24u * 3600u;

/* The index of the contact that makes room, -1 when none may. Favourites and
 * anonymous slots never leave. In order: the foreign contact (a Meshtastic
 * node) heard longest ago; the contact not heard for kDeadSecs heard longest
 * ago, only with clock_valid and unless the new contact is foreign and
 * overwrite is off; with overwrite on, the contact heard longest ago. */
template <typename IsForeign>
int pick(const ContactInfo *contacts, int n, uint32_t now, bool clock_valid, bool new_foreign,
	 bool overwrite, IsForeign isForeign)
{
	int best[3] = {-1, -1, -1};

	for (int i = 0; i < n; i++) {
		const ContactInfo &c = contacts[i];
		int tier;

		if (c.isFav() || c.type == ADV_TYPE_NONE) {
			continue;
		}
		if (isForeign(c)) {
			tier = 0;
		} else if (clock_valid && now >= c.lastmod && now - c.lastmod >= kDeadSecs &&
			   (!new_foreign || overwrite)) {
			tier = 1;
		} else if (overwrite) {
			tier = 2;
		} else {
			continue;
		}
		if (best[tier] < 0 || c.lastmod < contacts[best[tier]].lastmod) {
			best[tier] = i;
		}
	}
	for (int idx : best) {
		if (idx >= 0) {
			return idx;
		}
	}
	return -1;
}

} // namespace contact_eviction
