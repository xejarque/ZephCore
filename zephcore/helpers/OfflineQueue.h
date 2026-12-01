/*
 * SPDX-License-Identifier: MIT
 * The companion's offline queue: frames for the app, kept in a byte budget
 * so a short message takes its length and not a full frame's. Pure code,
 * host tested.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Frames, oldest first, each stored as one length byte and its bytes, in
 * _buf[_head, _end). The oldest leaving only moves _head; the frames are
 * moved down when a new one needs the room past _end, or when a frame in
 * the middle is dropped. */
template <size_t Bytes, size_t FrameMax>
class OfflineQueue {
	static_assert(FrameMax <= 255, "a frame's length is one byte");
	static_assert(Bytes >= FrameMax + 1, "the queue holds at least one frame");

public:
	enum class Push : uint8_t {
		STORED,          /* stored, nothing dropped */
		STORED_DROPPED,  /* stored once channel frames made room */
		DROPPED_NEW,     /* empty, or no room even without the channel frames: not stored */
	};

	/* Stores data, cut to FrameMax. When full, the oldest frames isChannel()
	 * says are channel messages leave until it fits; when all of them would
	 * not make room, the new frame is dropped and nothing queued is lost.
	 * *head_dropped is set when the frame peek() returned left. */
	Push push(const uint8_t *data, size_t len, bool (*isChannel)(const uint8_t *frame),
		  bool *head_dropped)
	{
		const size_t n = len > FrameMax ? FrameMax : len;
		const size_t need = n + 1;
		bool dropped = false;

		*head_dropped = false;
		if (n == 0 || (need > room() && need > room() + channelBytes(isChannel))) {
			return Push::DROPPED_NEW;
		}
		while (room() < need) {
			const size_t at = firstChannel(isChannel);

			*head_dropped = *head_dropped || at == _head;
			remove(at);
			dropped = true;
		}
		if (Bytes - _end < need) {
			memmove(_buf, &_buf[_head], _end - _head);
			_end -= _head;
			_head = 0;
		}
		_buf[_end] = (uint8_t)n;
		memcpy(&_buf[_end + 1], data, n);
		_end += need;
		_count++;
		return dropped ? Push::STORED_DROPPED : Push::STORED;
	}

	/* The oldest frame into dest (FrameMax bytes), left in the queue. */
	bool peek(uint8_t *dest, size_t &len) const
	{
		if (_count == 0) {
			return false;
		}
		len = _buf[_head];
		memcpy(dest, &_buf[_head + 1], len);
		return true;
	}

	/* The oldest frame leaves. */
	void pop()
	{
		if (_count == 0) {
			return;
		}
		_head += _buf[_head] + 1;
		_count--;
		if (_count == 0) {
			_head = _end = 0;
		}
	}

	int count() const { return _count; }
	size_t used() const { return _end - _head; }

private:
	uint8_t _buf[Bytes];
	size_t _head = 0;
	size_t _end = 0;
	int _count = 0;

	size_t room() const { return Bytes - used(); }

	size_t channelBytes(bool (*isChannel)(const uint8_t *frame)) const
	{
		size_t sum = 0;

		for (size_t at = _head; at < _end; at += _buf[at] + 1) {
			if (isChannel(&_buf[at + 1])) {
				sum += _buf[at] + 1;
			}
		}
		return sum;
	}

	size_t firstChannel(bool (*isChannel)(const uint8_t *frame)) const
	{
		size_t at = _head;

		while (!isChannel(&_buf[at + 1])) {
			at += _buf[at] + 1;
		}
		return at;
	}

	void remove(size_t at)
	{
		const size_t size = _buf[at] + 1;

		memmove(&_buf[at], &_buf[at + size], _end - at - size);
		_end -= size;
		_count--;
		if (_count == 0) {
			_head = _end = 0;
		}
	}
};
