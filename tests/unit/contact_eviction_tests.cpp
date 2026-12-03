// helpers/ContactEviction.h: which contact leaves a full table (ADR 0031).
#include "test.h"
#include "ContactEviction.h"

#include <cstring>

namespace {

constexpr uint32_t kNow = 1800000000;
constexpr uint32_t kDay = 24 * 3600;

ContactInfo contact(uint8_t id, uint32_t heard, bool foreign = false, bool fav = false)
{
    ContactInfo c{};
    c.id.pub_key[0] = id;
    c.type = foreign ? ADV_TYPE_CHAT : ADV_TYPE_REPEATER;
    c.flags = fav ? 0x01 : 0;
    c.lastmod = heard;
    c.sync_since = foreign ? 1 : 0;
    return c;
}

bool foreign(const ContactInfo &c) { return c.sync_since != 0; }

int pick(const ContactInfo *c, int n, bool new_foreign, bool overwrite, bool clock_valid = true)
{
    return contact_eviction::pick(c, n, kNow, clock_valid, new_foreign, overwrite, foreign);
}

} // namespace

TEST(evict_foreign_first, "UNIT-EVICT-001", "A full table drops the Meshtastic node heard longest ago first, before older MeshCore contacts") {
    ContactInfo c[] = {contact(1, kNow - 9 * kDay), contact(2, kNow - 2 * kDay, true),
                       contact(3, kNow - 1 * kDay, true), contact(4, kNow - 5 * kDay)};
    for (bool ov : {false, true}) {
        CHECK(pick(c, 4, false, ov) == 1);
        CHECK(pick(c, 4, true, ov) == 1);
    }
}

TEST(evict_dead_meshcore, "UNIT-EVICT-002", "With no Meshtastic node, the MeshCore contact not heard in 3 days heard longest ago leaves, overwrite off included") {
    ContactInfo c[] = {contact(1, kNow - 4 * kDay), contact(2, kNow - 9 * kDay), contact(3, kNow - 1 * kDay)};
    CHECK(pick(c, 3, false, false) == 1);
    CHECK(pick(c, 3, false, true) == 1);
    ContactInfo edge[] = {contact(1, kNow - contact_eviction::kDeadSecs + 1), contact(2, kNow - contact_eviction::kDeadSecs)};
    CHECK(pick(edge, 2, false, false) == 1);
}

TEST(evict_live_only_overwrite, "UNIT-EVICT-003", "A MeshCore contact heard in the last 3 days leaves only with overwrite on, the one heard longest ago") {
    ContactInfo c[] = {contact(1, kNow - 2 * kDay), contact(2, kNow - 1 * kDay)};
    CHECK(pick(c, 2, false, false) == -1);
    CHECK(pick(c, 2, false, true) == 0);
}

TEST(evict_foreign_newcomer, "UNIT-EVICT-004", "A new Meshtastic node drops a dead MeshCore contact only with overwrite on, and a live one never without it") {
    ContactInfo c[] = {contact(1, kNow - 9 * kDay), contact(2, kNow - 1 * kDay)};
    CHECK(pick(c, 2, true, false) == -1);
    CHECK(pick(c, 2, true, true) == 0);
}

TEST(evict_never_fav_or_anon, "UNIT-EVICT-005", "Favourites and anonymous slots never leave, and a clock behind a contact does not make it dead") {
    ContactInfo c[] = {contact(1, kNow - 9 * kDay, true, true), contact(2, kNow - 9 * kDay, false, true),
                       contact(3, kNow - 9 * kDay), contact(4, kNow + 5 * kDay)};
    c[2].type = ADV_TYPE_NONE;
    CHECK(pick(c, 4, false, false) == -1);
    CHECK(pick(c, 4, false, true) == 3);
}

TEST(evict_no_clock, "UNIT-EVICT-006", "With the clock not set no MeshCore contact counts as dead; Meshtastic nodes still make room") {
    ContactInfo c[] = {contact(1, kNow - 9 * kDay), contact(2, kNow - 1 * kDay, true)};
    CHECK(pick(c, 1, false, false, false) == -1);
    CHECK(pick(c, 2, false, false, false) == 1);
    CHECK(pick(c, 1, false, true, false) == 0);
}
