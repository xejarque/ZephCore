// helpers/OfflineQueue.h: the companion's offline queue, kept in a byte budget.
#include "test.h"
#include "OfflineQueue.h"

#include <vector>

namespace {

bool isChannel(const uint8_t *frame) { return frame[0] == 0x08; }

std::vector<uint8_t> frame(uint8_t type, size_t len, uint8_t fill)
{
    std::vector<uint8_t> f(len, fill);
    f[0] = type;
    return f;
}

template <size_t B, size_t M>
bool push(OfflineQueue<B, M> &q, const std::vector<uint8_t> &f, bool *head = nullptr)
{
    bool h = false;
    const bool stored = q.push(f.data(), f.size(), isChannel, &h) != OfflineQueue<B, M>::Push::DROPPED_NEW;
    if (head) *head = h;
    return stored;
}

template <size_t B, size_t M>
std::vector<uint8_t> peek(const OfflineQueue<B, M> &q)
{
    uint8_t buf[M];
    size_t len = 0;
    CHECK(q.peek(buf, len));
    return std::vector<uint8_t>(buf, buf + len);
}

} // namespace

TEST(offq_order, "UNIT-OFFQ-001", "Frames come out oldest first, each with its own length, and stay until popped") {
    OfflineQueue<64, 20> q;
    uint8_t buf[20];
    size_t len = 0;
    CHECK(!q.peek(buf, len));
    CHECK(push(q, frame(0x07, 3, 1)) && push(q, frame(0x08, 10, 2)));
    CHECK(q.count() == 2 && q.used() == 15);
    CHECK(peek(q) == frame(0x07, 3, 1) && peek(q) == frame(0x07, 3, 1));
    q.pop();
    CHECK(q.count() == 1 && peek(q) == frame(0x08, 10, 2));
    q.pop(); q.pop();
    CHECK(q.count() == 0 && q.used() == 0);
}

TEST(offq_bytes, "UNIT-OFFQ-002", "A frame takes its length plus one byte, and one longer than the maximum is cut") {
    OfflineQueue<173 * 4, 172> q;
    int n = 0;
    while (push(q, frame(0x07, 30, 5))) n++;
    CHECK(n == (173 * 4) / 31 && q.count() == n);
    OfflineQueue<64, 20> cut;
    CHECK(push(cut, frame(0x07, 40, 9)));
    CHECK(peek(cut) == frame(0x07, 20, 9) && cut.used() == 21);
}

TEST(offq_full_channel, "UNIT-OFFQ-003", "When full the oldest channel frames make room, as many as needed; direct frames stay") {
    OfflineQueue<40, 20> q;  // 4 frames of 9 bytes + length
    CHECK(push(q, frame(0x07, 9, 1)) && push(q, frame(0x08, 9, 2)) && push(q, frame(0x08, 9, 3)) && push(q, frame(0x07, 9, 4)));
    CHECK(q.used() == 40);
    bool head = true;
    CHECK(push(q, frame(0x07, 15, 5), &head) && !head);  // needs 16: both channel frames leave
    CHECK(q.count() == 3);
    CHECK(peek(q) == frame(0x07, 9, 1));
    q.pop();
    CHECK(peek(q) == frame(0x07, 9, 4));
    q.pop();
    CHECK(peek(q) == frame(0x07, 15, 5));
}

TEST(offq_full_direct, "UNIT-OFFQ-004", "Full with no channel frame that would make room, the new frame is dropped and nothing queued is lost") {
    OfflineQueue<40, 20> q;
    CHECK(push(q, frame(0x07, 9, 1)) && push(q, frame(0x08, 9, 2)) && push(q, frame(0x07, 9, 3)) && push(q, frame(0x07, 9, 4)));
    CHECK(!push(q, frame(0x08, 15, 5)));  // one channel frame frees 10 of the 16 needed
    CHECK(q.count() == 4 && q.used() == 40 && peek(q) == frame(0x07, 9, 1));
    CHECK(push(q, frame(0x08, 8, 6)));    // 9 fit once the channel frame leaves
    CHECK(q.count() == 4);
}

TEST(offq_head, "UNIT-OFFQ-005", "Dropping the frame peek returned is reported, so the app's pending confirm is cancelled") {
    OfflineQueue<20, 9> q;
    CHECK(push(q, frame(0x08, 9, 1)) && push(q, frame(0x07, 9, 2)));
    bool head = false;
    CHECK(push(q, frame(0x07, 9, 3), &head) && head);
    CHECK(q.count() == 2 && peek(q) == frame(0x07, 9, 2));
}

TEST(offq_wrap, "UNIT-OFFQ-006", "Room freed at the start by confirmed frames is used again, the frames keeping their order") {
    OfflineQueue<30, 9> q;
    CHECK(push(q, frame(0x07, 9, 1)) && push(q, frame(0x07, 9, 2)) && push(q, frame(0x07, 9, 3)));
    q.pop();
    CHECK(push(q, frame(0x07, 9, 4)));
    CHECK(q.count() == 3 && q.used() == 30);
    CHECK(peek(q) == frame(0x07, 9, 2)); q.pop();
    CHECK(peek(q) == frame(0x07, 9, 3)); q.pop();
    CHECK(peek(q) == frame(0x07, 9, 4)); q.pop();
    CHECK(q.count() == 0 && q.used() == 0);
}

TEST(offq_empty_frame, "UNIT-OFFQ-007", "An empty frame is not stored") {
    OfflineQueue<20, 9> q;
    const uint8_t none[1] = {0};
    bool head = true;
    using Q = OfflineQueue<20, 9>;
    CHECK(q.push(none, 0, isChannel, &head) == Q::Push::DROPPED_NEW && !head);
    CHECK(q.count() == 0 && q.used() == 0);
}
