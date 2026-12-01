#include "dispatcher_fixture.h"
#include <cstring>
using namespace test_support;

TEST(dispatch_send, "UNIT-DISPATCH-001", "Immediate wake delayed dispatch and exactly-once completion") {
    Fixture f; f.begin();
    f.dispatcher.sendPacket(f.packet(), 2, 20);
    CHECK(f.dispatcher.wakes == std::vector<uint32_t>({20}));
    f.clock.now = 119; f.dispatcher.loop(); CHECK(f.radio.attempts == 0);
    f.clock.now = 120; f.dispatcher.loop();
    CHECK(f.radio.sent == std::vector<std::vector<uint8_t>>({{9, 0, 0xAA}}));
    CHECK(f.pool.getFreeCount() == 31 && f.dispatcher.getNumSentFlood() == 0);
    f.complete(); f.dispatcher.loop();
    CHECK(f.radio.finished == 1 && f.pool.getFreeCount() == 32);
    CHECK(f.dispatcher.getNumSentFlood() == 1 && f.dispatcher.getTotalAirTime() == 100);
    f.dispatcher.sendPacket(f.packet(), 2, 0); CHECK(f.dispatcher.wakes.back() == 0);
    f.dispatcher.loop(); f.complete(); CHECK(f.pool.getFreeCount() == 32);
}
TEST(dispatch_timeout, "UNIT-DISPATCH-002", "TX timeout releases ownership and next send recovers") {
    Fixture f; f.begin(); f.dispatcher.sendPacket(f.packet(), 0); f.dispatcher.loop();
    f.clock.now = 400; f.dispatcher.loop(); CHECK(f.pool.getFreeCount() == 31);
    f.clock.now = 401; f.dispatcher.loop();  // expired, but the radio has not concluded: hold
    CHECK(f.dispatcher.failures == 0 && f.radio.finished == 0 && f.pool.getFreeCount() == 31);
    f.radio.active = false; f.dispatcher.loop();  // the radio's own TX watchdog gave up
    CHECK(f.dispatcher.failures == 1 && f.radio.finished == 1 && f.pool.getFreeCount() == 32);
    CHECK(f.dispatcher.getNumSentFlood() == 0 && f.dispatcher.getTotalAirTime() == 0);
    f.dispatcher.sendPacket(f.packet(), 0); f.dispatcher.loop(); f.complete();
    CHECK(f.dispatcher.getNumSentFlood() == 1 && f.pool.getFreeCount() == 32);
}
TEST(dispatch_refusal, "UNIT-DISPATCH-003", "Driver refusal preserves priority schedule and accounting") {
    Fixture f; f.begin(); f.radio.accept = false;
    auto p = f.packet(); f.dispatcher.sendPacket(p, 3); f.dispatcher.loop();
    CHECK(f.pool.getOutboundByIdx(0) == p && f.pool.getOutboundSchedule(0) == 200);
    CHECK(f.pool.peekNextOutboundPriority(200) == 3);
    CHECK(f.dispatcher.getTotalAirTime() == 0 && f.dispatcher.getNumSentFlood() == 0);
    f.clock.now = 199; f.dispatcher.loop(); CHECK(f.radio.attempts == 1);
    f.radio.accept = true; f.clock.now = 200; f.dispatcher.loop(); f.complete();
    CHECK(f.radio.attempts == 2 && f.pool.getFreeCount() == 32);
}
TEST(dispatch_lbt, "UNIT-DISPATCH-004", "LBT starvation survives interleaved retry-gap wakes") {
    Fixture f; f.begin(); f.radio.accept = false;
    f.dispatcher.sendPacket(f.packet(), 1);
    for (unsigned now = 100; now <= 60200; now += 100) {
        f.clock.now = now; f.dispatcher.loop();
        f.clock.now = now + 50; f.dispatcher.loop(); // RX wake while nothing is due
    }
    CHECK((f.dispatcher.getErrFlags() & ERR_EVENT_CAD_TIMEOUT) != 0);
    CHECK(f.radio.relaxations == 1 && f.radio.recoveries == 0);
    CHECK(f.dispatcher.getNumSentFlood() == 0 && f.pool.getOutboundTotal() == 1);
    f.radio.accept = true; f.clock.now = 60300; f.dispatcher.loop(); f.complete();
    CHECK(f.pool.getFreeCount() == 32);
    f.radio.accept = false; f.dispatcher.sendPacket(f.packet(), 1); f.dispatcher.loop();
    CHECK(f.radio.relaxations == 1); // successful send ended the old streak
    f.radio.accept = true; f.clock.now += 100; f.dispatcher.loop(); f.complete();
}
TEST(dispatch_final_gate, "UNIT-DISPATCH-005", "Final RX gate requeues without driver call or lost priority") {
    Fixture f; f.begin(); f.radio.block_final_gate = true;
    auto p = f.packet(); f.dispatcher.sendPacket(p, 3); f.dispatcher.loop();
    CHECK(f.radio.attempts == 0 && f.pool.getOutboundByIdx(0) == p);
    CHECK(f.pool.peekNextOutboundPriority(200) == 3 && f.dispatcher.wakes.back() == 100);
    f.radio.block_final_gate = false; f.clock.now = 200; f.dispatcher.loop(); f.complete();
    CHECK(f.pool.getFreeCount() == 32);
}
TEST(dispatch_busy_recovery, "UNIT-DISPATCH-006", "Persistent RX busy recovers and resumes sending") {
    Fixture f; f.begin(); f.radio.receiving = true;
    f.dispatcher.sendPacket(f.packet(), 0);
    f.clock.now = 101; f.dispatcher.loop(); CHECK(f.radio.attempts == 0);
    f.clock.now = 4102; f.dispatcher.loop();
    CHECK(f.radio.recoveries == 1 && f.radio.attempts == 1);
    CHECK((f.dispatcher.getErrFlags() & ERR_EVENT_CAD_TIMEOUT) != 0);
    f.complete(); CHECK(f.pool.getFreeCount() == 32);
}
TEST(dispatch_budget, "UNIT-DISPATCH-007", "Airtime budget gates and refills at the exact threshold") {
    Fixture f; f.begin(10); // 100ms initial budget, 50ms admission threshold
    f.dispatcher.sendPacket(f.packet(), 0); f.dispatcher.loop(); f.complete();
    f.dispatcher.sendPacket(f.packet(), 0); f.dispatcher.loop();
    CHECK(f.radio.attempts == 1 && f.dispatcher.wakes.back() == 501);
    f.clock.now = 599; f.dispatcher.loop(); CHECK(f.radio.attempts == 1);
    f.clock.now = 609; f.dispatcher.loop(); CHECK(f.radio.attempts == 2);
    f.complete(); CHECK(f.pool.getFreeCount() == 32);
}
TEST(dispatch_admin_budget, "UNIT-DISPATCH-008", "Due admin packet can transmit after budget depletion") {
    Fixture f; f.begin(10);
    f.dispatcher.sendPacket(f.packet(), 0); f.dispatcher.loop(); f.complete();
    f.dispatcher.sendPacket(f.packet(PAYLOAD_TYPE_REQ), 0, 10);
    f.dispatcher.loop(); CHECK(f.radio.attempts == 1);
    f.clock.now += 10; f.dispatcher.loop(); CHECK(f.radio.attempts == 2);
    f.complete(); CHECK(f.pool.getFreeCount() == 32);
}
TEST(dispatch_rx_drain, "UNIT-DISPATCH-009", "One wake drains RX ring rejects invalid packets and returns slots") {
    Fixture f; f.begin();
    f.radio.incoming = {{8}, {9, 0, 0xAA}, {0x49, 0, 0xAA}, {9, 0xC0, 0xAA}, {10, 0, 0xBB}};
    f.dispatcher.loop();
    CHECK(f.radio.incoming.empty() && f.dispatcher.received.size() == 2);
    CHECK(f.dispatcher.received[0]._snr == -9);
    CHECK(f.dispatcher.getNumRecvFlood() == 1 && f.dispatcher.getNumRecvDirect() == 1);
    CHECK(f.dispatcher.getReceiveAirTime() == 200 && f.pool.getFreeCount() == 32);
}
TEST(dispatch_rx_ownership, "UNIT-DISPATCH-010", "Manual hold and delayed retransmit retain correct ownership") {
    Fixture f; f.begin(); f.dispatcher.action = ACTION_MANUAL_HOLD;
    f.radio.incoming = {{9, 0, 0xAA}}; f.dispatcher.loop();
    CHECK(f.dispatcher.held.size() == 1 && f.pool.getFreeCount() == 31);
    f.dispatcher.releasePacket(f.dispatcher.held[0]); f.dispatcher.held.clear();
    f.dispatcher.action = ACTION_RETRANSMIT_DELAYED(3, 200);
    f.radio.incoming = {{9, 0, 0xBB}}; f.dispatcher.loop();
    CHECK(f.pool.getOutboundTotal() == 1 && f.radio.attempts == 0);
    CHECK(f.dispatcher.wakes.back() == 200 && f.pool.peekNextOutboundPriority(300) == 3);
    f.clock.now = 300; f.dispatcher.loop(); f.complete(); CHECK(f.pool.getFreeCount() == 32);
}
TEST(dispatch_maintenance, "UNIT-DISPATCH-011", "Maintenance never consumes TX completion and reports CAD changes") {
    Fixture f; f.begin(); f.dispatcher.sendPacket(f.packet(), 0); f.dispatcher.loop();
    f.radio.completion = true; auto queries = f.radio.completion_queries;
    f.dispatcher.maintenanceLoop(); CHECK(f.radio.completion_queries == queries && f.radio.completion);
    f.radio.cad_offset = 2; f.dispatcher.maintenanceLoop(); f.dispatcher.maintenanceLoop();
    CHECK(f.dispatcher.offsets == std::vector<int8_t>({2}));
    CHECK(f.radio.cad_ticks == 3 && f.radio.radio_ticks == 3);
    f.dispatcher.loop(); CHECK(f.dispatcher.getNumSentFlood() == 1 && f.pool.getFreeCount() == 32);
}
TEST(dispatch_stall, "UNIT-DISPATCH-012", "Stall watchdog latches without perpetual immediate deadline") {
    Fixture f; f.begin(); f.radio.recv_mode = false; f.dispatcher.maintenanceLoop();
    CHECK(f.dispatcher.msUntilNextMaintenance() == 8000);
    f.clock.now += 8001; f.dispatcher.maintenanceLoop();
    CHECK((f.dispatcher.getErrFlags() & ERR_EVENT_STARTRX_TIMEOUT) != 0);
    CHECK(f.dispatcher.msUntilNextMaintenance() == mesh::MAINTENANCE_IDLE);
    f.radio.maintenance = 75; CHECK(f.dispatcher.msUntilNextMaintenance() == 75);
}
TEST(dispatch_invalid_send, "UNIT-DISPATCH-013", "Invalid outbound packet releases slot without queue wake") {
    Fixture f; f.begin();
    auto p = f.packet(); p->path_len = 0xC0; f.dispatcher.sendPacket(p, 0);
    p = f.packet(); p->payload_len = 185; f.dispatcher.sendPacket(p, 0);
    CHECK(f.pool.getFreeCount() == 32 && f.pool.getOutboundTotal() == 0 && f.dispatcher.wakes.empty());
    std::vector<mesh::Packet*> held;
    for (int i = 0; i < 32; ++i) held.push_back(f.packet());
    CHECK(f.dispatcher.obtainNewPacket() == nullptr);
    CHECK((f.dispatcher.getErrFlags() & ERR_EVENT_FULL) != 0);
    for (auto slot : held) f.dispatcher.releasePacket(slot);
    f.dispatcher.resetStats(); CHECK(f.dispatcher.getErrFlags() == 0);
}
TEST(dispatch_truncated_header, "UNIT-DISPATCH-014", "Dispatcher parser rejects incomplete route headers before reading") {
    Fixture f; f.begin();
    for (uint8_t header : {0x08, 0x09, 0x0A, 0x0B}) {
        unsigned required = (header == 0x08 || header == 0x0B) ? 6 : 2;
        for (unsigned len = 1; len < required; ++len) {
            std::vector<uint8_t> input(len, 0); if (len) input[0] = header;
            mesh::Packet p;
            CHECK(!f.dispatcher.tryParsePacket(&p, input.data(), len));
        }
    }
    mesh::Packet p;
    CHECK(!f.dispatcher.tryParsePacket(&p, nullptr, 0));
    CHECK(!f.dispatcher.tryParsePacket(&p, nullptr, -1));
    std::vector<uint8_t> oversized(256, 0);
    CHECK(!f.dispatcher.tryParsePacket(&p, oversized.data(), 256));
}
TEST(dispatch_airtime_reset, "UNIT-DISPATCH-015", "TX accounting uses modem airtime across stats reset while active") {
    Fixture f; f.begin();
    f.dispatcher.sendPacket(f.packet(PAYLOAD_TYPE_TXT_MSG, ROUTE_TYPE_DIRECT), 0);
    f.dispatcher.loop(); f.clock.now = 350;
    f.dispatcher.resetStats(); f.complete();
    CHECK(f.dispatcher.getNumSentDirect() == 1 && f.dispatcher.getNumSentFlood() == 0);
    CHECK(f.dispatcher.getTotalAirTime() == 100); // wall time was 250ms
    CHECK(f.radio.finished == 1 && f.pool.getFreeCount() == 32);
}
TEST(dispatch_clock_wrap, "UNIT-DISPATCH-016", "Delayed send and TX expiry operate across clock wrap") {
    Fixture f; f.clock.now = 0xFFFFFFF0u; f.begin();
    f.dispatcher.sendPacket(f.packet(), 1, 32);
    f.clock.now = 0x0Fu; f.dispatcher.loop(); CHECK(f.radio.attempts == 0);
    f.clock.now = 0x10u; f.dispatcher.loop(); CHECK(f.radio.attempts == 1);
    f.clock.now = 0x10u + 301u; f.dispatcher.loop(); CHECK(f.dispatcher.failures == 0);
    f.radio.active = false; f.dispatcher.loop();
    CHECK(f.dispatcher.failures == 1 && f.pool.getFreeCount() == 32);
}
TEST(dispatch_generated_rx, "UNIT-DISPATCH-017", "Generated dispatcher inputs obey version header and path bounds") {
    Fixture f; f.begin(); uint32_t seed = 0xD15CA7C4;
    for (unsigned len = 0; len <= 255; ++len) for (unsigned n = 0; n < 16; ++n) {
        std::vector<uint8_t> input(len);
        for (auto& b : input) b = nextRandom(seed) >> 24;
        mesh::Packet p;
        if (f.dispatcher.tryParsePacket(&p, input.data(), len)) {
            CHECK(p.getPayloadVer() == 0 && p.getPathHashSize() <= 3);
            CHECK(p.getPathByteLen() <= 64 && p.payload_len <= 184);
            CHECK(p.getRawLength() == int(len));
        }
    }
    // Retain the existing Dispatcher contract for a complete, empty-payload frame.
    // Packet::readFrom has a stricter nonempty-payload contract; don't conflate them.
    const uint8_t empty[] = {9, 0}; mesh::Packet p;
    CHECK(f.dispatcher.tryParsePacket(&p, empty, sizeof(empty)) && p.payload_len == 0);
}

TEST(dispatch_foreign_rx, "UNIT-DISPATCH-018", "A consumed foreign frame never reaches the MeshCore parser") {
    Fixture f; f.begin();
    const std::vector<uint8_t> meshcore = {9, 0, 0xAA}, other = {0xDE, 0xAD, 0xBE, 0xEF, 1, 2, 3};
    f.radio.incoming = {other, meshcore};
    f.dispatcher.consume_foreign = true; f.dispatcher.loop();
    CHECK(f.dispatcher.foreign_rx.size() == 2 && f.dispatcher.received.empty());
    CHECK(f.pool.getFreeCount() == 32);  // nothing was allocated for a consumed frame
    f.radio.incoming = {meshcore};
    f.dispatcher.consume_foreign = false; f.dispatcher.loop();
    CHECK(f.dispatcher.foreign_rx.size() == 3 && f.dispatcher.received.size() == 1);
    CHECK(f.dispatcher.received[0].header == 9 && f.dispatcher.received[0].payload_len == 1);
}
TEST(dispatch_foreign_tx, "UNIT-DISPATCH-019", "A foreign frame goes out as its payload alone, flagged for the radio") {
    Fixture f; f.begin();
    std::vector<uint8_t> frame(40);
    for (size_t i = 0; i < frame.size(); i++) frame[i] = (uint8_t)(i * 3 + 1);
    CHECK(f.dispatcher.sendForeign(frame.data(), (int)frame.size(), 1, 0));
    CHECK(!f.dispatcher.sendForeign(frame.data(), 0, 1, 0));
    std::vector<uint8_t> big(256, 1);
    CHECK(!f.dispatcher.sendForeign(big.data(), (int)big.size(), 1, 0));
    f.dispatcher.loop();
    CHECK(f.radio.sent.size() == 1 && f.radio.sent[0] == frame && f.radio.sent_foreign[0]);
    f.complete();
    CHECK(f.pool.getFreeCount() == 32 && f.dispatcher.successes == 1);
    // A MeshCore packet queued afterwards is not flagged and keeps its framing.
    f.dispatcher.sendPacket(f.packet(), 2, 0); f.dispatcher.loop();
    CHECK(f.radio.sent.size() == 2 && !f.radio.sent_foreign[1] &&
          f.radio.sent[1] == std::vector<uint8_t>({9, 0, 0xAA}));
    f.complete();
}

TEST(dispatch_foreign_airtime, "UNIT-DISPATCH-021", "A foreign TX is charged its own airtime on its payload length and is not a MeshCore flood") {
    Fixture f; f.begin();
    std::vector<uint8_t> frame(40, 7);
    CHECK(f.dispatcher.sendForeign(frame.data(), (int)frame.size(), 1, 0));
    f.dispatcher.loop(); f.complete();
    CHECK(f.radio.foreign_airtime_len == 40 && f.dispatcher.getTotalAirTime() == 60);
    CHECK(f.dispatcher.getNumSentFlood() == 0 && f.dispatcher.getNumSentDirect() == 0);
    f.dispatcher.sendPacket(f.packet(), 2, 0); f.dispatcher.loop(); f.complete();
    CHECK(f.dispatcher.getTotalAirTime() == 160 && f.dispatcher.getNumSentFlood() == 1);
}

TEST(dispatch_foreign_rx_airtime, "UNIT-DISPATCH-022", "A consumed foreign frame counts as receive airtime, with its own preamble; a MeshCore one with the MeshCore estimate") {
    Fixture f; f.begin();
    const std::vector<uint8_t> meshcore = {9, 0, 0xAA}, other(30, 0xDE);
    f.radio.incoming = {other};
    f.dispatcher.consume_foreign = true; f.dispatcher.loop();
    CHECK(f.radio.foreign_airtime_len == 30 && f.dispatcher.getReceiveAirTime() == 60);
    f.radio.incoming = {meshcore};
    f.dispatcher.consume_foreign = false; f.dispatcher.loop();
    CHECK(f.dispatcher.getReceiveAirTime() == 160);
}

TEST(dispatch_foreign_airtime_total, "UNIT-DISPATCH-037", "Foreign airtime counts the foreign frames heard and sent, and no MeshCore one") {
    Fixture f; f.begin();
    std::vector<uint8_t> frame(40, 7);
    CHECK(f.dispatcher.sendForeign(frame.data(), (int)frame.size(), 1, 0));
    f.dispatcher.loop(); f.complete();
    CHECK(f.dispatcher.getForeignAirTime() == 60);
    f.dispatcher.sendPacket(f.packet(), 2, 0); f.dispatcher.loop(); f.complete();
    CHECK(f.dispatcher.getForeignAirTime() == 60 && f.dispatcher.getTotalAirTime() == 160);
    const std::vector<uint8_t> meshcore = {9, 0, 0xAA}, other(30, 0xDE);
    f.radio.incoming = {other};
    f.dispatcher.consume_foreign = true; f.dispatcher.loop();
    CHECK(f.dispatcher.getForeignAirTime() == 120);
    f.radio.incoming = {meshcore};
    f.dispatcher.consume_foreign = false; f.dispatcher.loop();
    CHECK(f.dispatcher.getForeignAirTime() == 120 && f.dispatcher.getReceiveAirTime() == 160);
}

TEST(dispatch_foreign_heard_airtime, "UNIT-DISPATCH-038", "The airtime of a frame offered as foreign is readable while it is handled, and only a consumed one stays counted") {
    Fixture f; f.begin();
    const std::vector<uint8_t> meshcore = {9, 0, 0xAA}, other(30, 0xDE);
    CHECK(f.dispatcher.getHeardForeignAirTime() == 0);
    f.radio.incoming = {other};
    f.dispatcher.consume_foreign = true; f.dispatcher.loop();
    CHECK(f.dispatcher.heard_air.size() == 1 && f.dispatcher.heard_air[0] == 60);
    CHECK(f.dispatcher.getHeardForeignAirTime() == 0 && f.dispatcher.getForeignAirTime() == 60);
    f.radio.incoming = {meshcore};
    f.dispatcher.consume_foreign = false; f.dispatcher.loop();
    CHECK(f.dispatcher.heard_air.size() == 2 && f.dispatcher.heard_air[1] == 60);
    CHECK(f.dispatcher.getHeardForeignAirTime() == 0 && f.dispatcher.getForeignAirTime() == 60);
}

TEST(dispatch_foreign_queue, "UNIT-DISPATCH-023", "Foreign frames in the queue are counted, and the lowest priority leaves after a due MeshCore packet") {
    Fixture f; f.begin();
    CHECK(f.dispatcher.getForeignQueued() == 0);
    std::vector<uint8_t> frame(30, 9);
    for (int i = 0; i < 3; i++) CHECK(f.dispatcher.sendForeign(frame.data(), (int)frame.size(), 0xFE, 0));
    f.dispatcher.sendPacket(f.packet(), 5, 0);
    CHECK(f.dispatcher.getForeignQueued() == 3);
    f.dispatcher.loop();
    CHECK(f.radio.sent.size() == 1 && !f.radio.sent_foreign[0]);   // the MeshCore packet first
    f.complete();
    f.clock.now += 100;                                            // the wait drawn after our own TX
    f.dispatcher.loop();
    CHECK(f.radio.sent.size() == 2 && f.radio.sent_foreign[1]);     // then the foreign ones
    CHECK(f.dispatcher.getForeignQueued() == 2);
}

TEST(dispatch_tx_wake, "UNIT-DISPATCH-028", "A later packet never delays the wake of a sooner one, and the next packet keeps a wake after the first is sent") {
    Fixture f; f.begin();
    f.dispatcher.sendPacket(f.packet(), 2, 100);
    f.dispatcher.sendPacket(f.packet(), 2, 600);
    CHECK(f.dispatcher.wakes == std::vector<uint32_t>({100}));   // the 600 ms packet left the armed wake alone
    f.clock.now = 200; f.dispatcher.loop();
    CHECK(f.radio.sent.size() == 1);
    f.complete();
    f.dispatcher.loop();
    CHECK(f.dispatcher.wakes.back() == 500);                     // armed for the packet still waiting
    f.clock.now = 700; f.dispatcher.loop(); f.complete();
    CHECK(f.radio.sent.size() == 2);
    Fixture g; g.begin();
    g.dispatcher.sendPacket(g.packet(), 2, 600);
    g.dispatcher.sendPacket(g.packet(), 2, 100);
    CHECK(g.dispatcher.wakes == std::vector<uint32_t>({600, 100}));   // a sooner packet moves it forward
    g.clock.now = 200; g.dispatcher.loop(); g.complete(); g.dispatcher.loop();
    CHECK(g.dispatcher.wakes.back() == 500);
    g.clock.now = 700; g.dispatcher.loop(); g.complete();
}

TEST(dispatch_recontend_busy, "UNIT-DISPATCH-029", "A packet whose turn met a busy channel draws its wait again when it comes free, and does not go out with the end of the frame") {
    Fixture f; f.begin();
    f.dispatcher.sendPacket(f.packet(), 2, 50);
    f.radio.receiving = true; f.clock.now = 160; f.dispatcher.loop();
    CHECK(f.radio.attempts == 0);
    f.radio.receiving = false; f.clock.now = 500; f.dispatcher.loop();
    CHECK(f.radio.attempts == 0 && f.pool.getOutboundSchedule(0) == 600);
    f.clock.now = 599; f.dispatcher.loop(); CHECK(f.radio.attempts == 0);
    f.clock.now = 600; f.dispatcher.loop(); CHECK(f.radio.attempts == 1);
    f.complete();
}
TEST(dispatch_recontend_frame, "UNIT-DISPATCH-030", "After a frame heard or sent, a due packet waits; one still ahead keeps its slot") {
    Fixture f; f.begin();
    f.dispatcher.sendPacket(f.packet(), 2, 0);
    f.dispatcher.sendPacket(f.packet(), 2, 0);
    f.dispatcher.sendPacket(f.packet(), 3, 5000);
    f.dispatcher.loop(); CHECK(f.radio.sent.size() == 1);
    f.complete();
    CHECK(f.radio.sent.size() == 1 && f.pool.getOutboundSchedule(0) == 200 && f.pool.getOutboundSchedule(1) == 5100);
    f.clock.now = 200; f.radio.incoming = {{9, 0, 0xAA}};
    f.dispatcher.loop();                                           // due as the frame ends: it draws again
    CHECK(f.radio.sent.size() == 1 && f.pool.getOutboundSchedule(0) == 300 && f.pool.getOutboundSchedule(1) == 5100);
    f.clock.now = 300; f.dispatcher.loop(); f.complete();
    CHECK(f.radio.sent.size() == 2);
    f.clock.now = 5100; f.dispatcher.loop(); f.complete();
}

TEST(dispatch_recontend_foreign, "UNIT-DISPATCH-031", "After a frame every waiting foreign frame draws again, due or not; a MeshCore packet still ahead keeps its slot") {
    Fixture f; f.begin();
    std::vector<uint8_t> frame(30, 9);
    CHECK(f.dispatcher.sendForeign(frame.data(), (int)frame.size(), 0xFE, 5000, 2, -8));
    f.dispatcher.sendPacket(f.packet(), 2, 5000);
    CHECK(f.pool.getOutboundByIdx(0)->tx_window == 2 && f.pool.getOutboundByIdx(0)->_snr == -8);
    f.clock.now = 1000; f.radio.incoming = {{9, 0, 0xAA}};
    f.dispatcher.loop();
    CHECK(f.pool.getOutboundSchedule(0) == 1100 && f.pool.getOutboundSchedule(1) == 5100);
    while (f.pool.getOutboundTotal() > 0) f.pool.free(f.pool.removeOutboundByIdx(0));
}

TEST(dispatch_tx_stalls, "UNIT-DISPATCH-020", "TX stalls are counted per cause with age and longest streak") {
    mesh::TxStall lbt, rx;
    char buf[96];
    mesh::formatTxStalls(buf, sizeof(buf), lbt, rx, 5000);
    CHECK(std::string(buf) == "lbt n=0 | rx n=0");
    lbt.record(10000, 4100);
    lbt.record(20000, 8200);
    lbt.record(30000, 4100);
    rx.record(0, 4050);  // uptime 0 still reads as "happened"
    mesh::formatTxStalls(buf, sizeof(buf), lbt, rx, 95000);
    CHECK(std::string(buf) == "lbt n=3 ago=65s max=8200ms | rx n=1 ago=94s max=4050ms");
    CHECK(mesh::formatTxStalls(buf, 8, lbt, rx, 95000) > 8);  // truncated, never overrun
    CHECK(std::strlen(buf) == 7);
}
TEST(dispatch_foreign_needs_radio, "UNIT-DISPATCH-024", "A radio that cannot take a second sync word is never handed a foreign frame") {
    Fixture f; f.begin();
    f.radio.foreign_capable = false;
    std::vector<uint8_t> frame(40, 7);
    CHECK(!f.dispatcher.sendForeign(frame.data(), (int)frame.size(), 1, 0));
    CHECK(f.pool.getFreeCount() == 32 && f.dispatcher.getForeignQueued() == 0);
    f.dispatcher.loop();
    CHECK(f.radio.sent.empty());
}
TEST(dispatch_foreign_not_logged_raw, "UNIT-DISPATCH-025", "A consumed foreign frame is not logged as a raw MeshCore packet; a MeshCore one is") {
    Fixture f; f.begin();
    const std::vector<uint8_t> meshcore = {9, 0, 0xAA}, other = {0xDE, 0xAD, 0xBE, 0xEF, 1, 2, 3};
    f.radio.incoming = {other, other};
    f.dispatcher.consume_foreign = true; f.dispatcher.loop();
    CHECK(f.dispatcher.foreign_rx.size() == 2 && f.dispatcher.raw_logged == 0);
    f.radio.incoming = {meshcore};
    f.dispatcher.consume_foreign = false; f.dispatcher.loop();
    CHECK(f.dispatcher.raw_logged == 1);
}

TEST(dispatch_foreign_long, "UNIT-DISPATCH-026", "A foreign frame up to 255 bytes goes out whole, its tail slot comes back, and when the slots are used the frame is refused") {
    Fixture f; f.begin();
    std::vector<uint8_t> frame(255);
    for (size_t i = 0; i < frame.size(); i++) frame[i] = (uint8_t)(i * 5 + 3);
    CHECK(f.dispatcher.sendForeign(frame.data(), (int)frame.size(), 1, 0));
    CHECK(f.dispatcher.getForeignQueued() == 1 && f.pool.getFreeCount() == 31);
    f.dispatcher.loop();
    CHECK(f.radio.sent.size() == 1 && f.radio.sent[0] == frame && f.radio.sent_foreign[0]);
    f.complete();
    CHECK(f.radio.foreign_airtime_len == 255 && f.pool.getFreeCount() == 32);
    std::vector<uint8_t> edge(184, 7), over(185, 9);                                  // 184 needs no slot, 185 does
    for (int i = 0; i < mesh::ForeignTail::SLOTS; i++) CHECK(f.dispatcher.sendForeign(over.data(), (int)over.size(), 1, 10000));
    CHECK(!f.dispatcher.sendForeign(over.data(), (int)over.size(), 1, 10000));         // no slot left
    CHECK(f.dispatcher.sendForeign(edge.data(), (int)edge.size(), 1, 10000));          // a short frame does not need one
    CHECK(f.pool.getFreeCount() == 32 - mesh::ForeignTail::SLOTS - 1);
    f.clock.now += 10001;
    for (int i = 0; i < mesh::ForeignTail::SLOTS + 1; i++) { f.dispatcher.loop(); f.complete(); f.clock.now += 100; }
    CHECK(f.pool.getFreeCount() == 32 && f.radio.sent.size() == (size_t)mesh::ForeignTail::SLOTS + 2);
    CHECK(f.dispatcher.sendForeign(over.data(), (int)over.size(), 1, 0));              // the slots are free again
}
TEST(dispatch_foreign_expiry, "UNIT-DISPATCH-027", "A foreign TX is given 1.5 x its own airtime before it is abandoned, not the MeshCore one") {
    Fixture f; f.begin();
    f.radio.foreign_airtime = 1000;
    std::vector<uint8_t> frame(40, 7);
    CHECK(f.dispatcher.sendForeign(frame.data(), (int)frame.size(), 1, 0));
    const uint32_t start = f.clock.now;
    f.dispatcher.loop(); CHECK(f.radio.sent.size() == 1);
    f.radio.active = false;
    f.clock.now = start + 1500; f.dispatcher.loop();               // past MeshCore's 300 ms, within its own 1500
    CHECK(f.dispatcher.failures == 0 && f.radio.finished == 0);
    f.clock.now = start + 1501; f.dispatcher.loop();
    CHECK(f.dispatcher.failures == 1 && f.radio.finished == 1 && f.pool.getFreeCount() == 32);
}

TEST(dispatch_hold_no_stale, "UNIT-DISPATCH-032", "A live transmit hold ends at its time and a stamp left by begin() never suppresses the CAD recovery") {
    Fixture f; f.begin();                                             // begin() stamps next_tx_time, no hold
    f.clock.now = 100u + 0x80000001u;                                 // 24.9 days without a busy transmit
    f.radio.receiving = true;
    f.dispatcher.sendPacket(f.packet(), 0); f.dispatcher.loop();
    CHECK(f.radio.recoveries == 0);
    for (uint32_t i = 0; i < 5; ++i) { f.clock.now += 1000; f.dispatcher.loop(); }
    CHECK(f.radio.recoveries == 1 && f.radio.attempts == 1);           // the CAD timeout still fires
    f.complete(); CHECK(f.pool.getFreeCount() == 32);

    Fixture g; g.begin(); g.radio.receiving = true;                    // a live hold, armed at 100
    g.dispatcher.sendPacket(g.packet(), 0); g.dispatcher.loop();
    CHECK(g.dispatcher.wakes.back() == 101);
    g.radio.receiving = false; g.clock.now = 200; g.dispatcher.loop();
    CHECK(g.radio.attempts == 0 && g.pool.getOutboundSchedule(0) == 300);
    g.clock.now = 300; g.dispatcher.loop();
    CHECK(g.radio.attempts == 1); g.complete(); CHECK(g.pool.getFreeCount() == 32);
}

TEST(dispatch_foreign_residual, "UNIT-DISPATCH-034", "Releasing a slot that carries another use's transport codes never hands back a foreign tail") {
    Fixture f; f.begin();
    // A received TRANSPORT_FLOOD leaves a region code in the slot, MeshCore's second code zero.
    std::vector<uint8_t> flood(8, 0);
    flood[0] = uint8_t((PAYLOAD_TYPE_TXT_MSG << 2) | ROUTE_TYPE_TRANSPORT_FLOOD);
    flood[1] = 0x34; flood[2] = 0x12;
    flood[6] = 0xAA; flood[7] = 0xBB;
    std::vector<mesh::Packet*> held;
    while (auto q = f.dispatcher.obtainNewPacket()) held.push_back(q);
    CHECK(held.size() == 32);
    auto p = held.front(); held.erase(held.begin());
    CHECK(f.dispatcher.tryParsePacket(p, flood.data(), (int)flood.size()));
    CHECK(p->transport_codes[0] == 0x1234 && p->transport_codes[1] == 0);
    f.dispatcher.releasePacket(p);
    CHECK(f.dispatcher.obtainNewPacket() == p);            // the pool hands the freed slot out again
    for (auto q : held) f.dispatcher.releasePacket(q);
    // A long foreign frame now owns the first tail slot.
    std::vector<uint8_t> over(200, 7);
    CHECK(f.dispatcher.sendForeign(over.data(), (int)over.size(), 1, 10000));
    // The app sends a raw frame with the foreign header byte and it does not parse.
    const uint8_t bad[] = {0xFD, 0x00};
    CHECK(!f.dispatcher.tryParsePacket(p, bad, sizeof(bad)));
    f.dispatcher.releasePacket(p);
    // Only the tail slots nobody holds are takeable.
    int taken = 0;
    for (int i = 0; i < mesh::ForeignTail::SLOTS; i++) {
        if (f.dispatcher.sendForeign(over.data(), (int)over.size(), 1, 10000)) taken++;
    }
    CHECK(taken == mesh::ForeignTail::SLOTS - 1);
}

TEST(dispatch_budget_long_idle, "UNIT-DISPATCH-033", "Budget refill survives a long silence and keeps the division remainder") {
    Fixture f; f.dispatcher.window = 3600000; f.begin(10);              // 360 s budget
    f.radio.airtime = 400000;                                          // one send drains it
    f.dispatcher.sendPacket(f.packet(), 0); f.dispatcher.loop(); f.complete();
    CHECK(f.dispatcher.getRemainingTxBudget() == 0);
    f.radio.airtime = 100;
    f.clock.now = 100u + 429496800u;                                   // 4.97 days: elapsed * 10 passes 2^32
    f.dispatcher.sendPacket(f.packet(), 0); f.dispatcher.loop();
    CHECK(f.radio.attempts == 2 && f.dispatcher.getRemainingTxBudget() == 360000);
    f.complete();

    Fixture g; g.begin(10);                                            // 100 ms budget, 50 ms threshold
    g.dispatcher.sendPacket(g.packet(), 0); g.dispatcher.loop(); g.complete();
    g.dispatcher.sendPacket(g.packet(), 0); g.dispatcher.loop();       // budget 0: held
    g.clock.now = 115; g.dispatcher.loop(); CHECK(g.dispatcher.getRemainingTxBudget() == 1);
    g.clock.now = 130; g.dispatcher.loop(); CHECK(g.dispatcher.getRemainingTxBudget() == 3);  // 5 ms carried
    g.clock.now = 600; g.dispatcher.loop(); CHECK(g.radio.attempts == 2);
    g.complete(); CHECK(g.pool.getFreeCount() == 32);

    Fixture h; h.begin(11);                                            // 110 ms budget
    h.dispatcher.sendPacket(h.packet(), 0); h.dispatcher.loop(); h.complete();
    h.dispatcher.sendPacket(h.packet(), 0);
    for (uint32_t t = 100; t <= 200; t += 10) { h.clock.now = t; h.dispatcher.loop(); }
    CHECK(h.radio.attempts == 1 && h.dispatcher.getRemainingTxBudget() == 21);  // 10 + 11 % of 100 ms
    h.clock.now = 1000; h.dispatcher.loop(); h.complete(); CHECK(h.pool.getFreeCount() == 32);
}

TEST(dispatch_tx_abandoned, "UNIT-DISPATCH-035", "A transmit the driver gives up on before its expiry arms a wake for it, and a packet queued behind goes out then") {
    Fixture f; f.begin();
    f.dispatcher.sendPacket(f.packet(), 2, 0);
    f.dispatcher.loop(); f.radio.active = false;                       // concluded with an error, no completion
    f.clock.now = 150; f.dispatcher.loop();                            // the TX_DONE wake, expiry at 400
    CHECK(f.radio.sent.size() == 1 && f.dispatcher.failures == 0);     // held: the expiry is still the bound
    CHECK(f.pool.getFreeCount() == 31 && f.pool.getOutboundTotal() == 0);
    CHECK(f.dispatcher.msUntilNextMaintenance() == 251);               // and the loop can sleep until it
    f.dispatcher.sendPacket(f.packet(), 2, 0);                         // one waits behind the abandoned TX
    f.clock.now = 400; f.dispatcher.loop();
    CHECK(f.dispatcher.failures == 0 && f.radio.sent.size() == 1);     // at the expiry itself still held
    f.clock.now = 401;
    CHECK(f.dispatcher.msUntilNextMaintenance() == 0);                 // already past expiry: wake at once
    f.dispatcher.loop();
    CHECK(f.dispatcher.failures == 1 && f.radio.finished == 1 && f.radio.sent.size() == 2);
    f.complete(); CHECK(f.pool.getFreeCount() == 32);
}

TEST(dispatch_sleep_no_redraw, "UNIT-DISPATCH-036", "A chip that is not command-ready keeps a due packet's schedule; only a busy channel draws it again") {
    Fixture f; f.begin();
    f.dispatcher.sendPacket(f.packet(), 2, 0);
    f.radio.ready = false; f.dispatcher.loop();                        // RX duty-cycle sleep: BUSY, channel free
    CHECK(f.radio.attempts == 0 && f.pool.getOutboundSchedule(0) == 100);
    CHECK(f.dispatcher.wakes.back() == 101);
    f.radio.ready = true; f.clock.now = 200; f.dispatcher.loop();
    CHECK(f.radio.attempts == 1 && f.pool.getOutboundTotal() == 0);    // its turn stands: no second draw
    f.complete(); CHECK(f.pool.getFreeCount() == 32);

    Fixture g; g.begin();                                              // the busy channel still draws again
    g.dispatcher.sendPacket(g.packet(), 2, 0);
    g.radio.receiving = true; g.dispatcher.loop();
    CHECK(g.radio.attempts == 0 && g.pool.getOutboundSchedule(0) == 100);
    g.radio.receiving = false; g.clock.now = 200; g.dispatcher.loop();
    CHECK(g.radio.attempts == 0 && g.pool.getOutboundSchedule(0) == 300);
    g.clock.now = 300; g.dispatcher.loop(); CHECK(g.radio.attempts == 1);
    g.complete();
}
