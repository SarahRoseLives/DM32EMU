// SPDX-License-Identifier: MIT
// The HR_C7000 prompt FIFO (modem-hrc7000.md 8.4): 64-byte chunks to
// 0x16000980, two halves, AUDIO_CONTROL b31 full, a 4 ms drain; with b7 set
// its audio modulates FM transmit and arrives unchanged in the receiver's FM
// RX RAM halves.
#include "machine.hpp"
#include "rf_channel.hpp"

#include "test_util.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

constexpr uint32_t SYS_BASE = 0x11000000;
constexpr uint32_t GPIOA = 0x14020000;
constexpr uint32_t CS = 1u << 24;
constexpr uint32_t CLK = 1u << 7;
constexpr uint32_t DATA = 1u << 8;
constexpr uint64_t CPU_PER_MS = 168000;	// 168 MHz CPU clock

uint32_t audio_control(Machine &m) { return m.read32(SYS_BASE + 0x080); }

void push_chunk(Machine &m, const int16_t *s)
{
	for (uint32_t i = 0; i < 32; i++) {
		m.write8(Machine::MODEM_RAM_BASE + 0x980 + 2 * i, (uint8_t)s[i]);
		m.write8(Machine::MODEM_RAM_BASE + 0x980 + 2 * i + 1, (uint8_t)((uint16_t)s[i] >> 8));
	}
}

void pins(Machine &m, uint32_t dr)
{
	m.write32(GPIOA + 0x04, CS | CLK | DATA);
	m.write32(GPIOA + 0x00, dr);
}

void fd_write(Machine &m, uint8_t reg, uint16_t value)
{
	pins(m, CS | CLK | DATA);
	pins(m, CLK | DATA);
	for (int i = 23; i >= 0; i--) {
		const bool v = (((uint32_t)reg << 16 | value) >> i) & 1u;
		pins(m, v ? DATA : 0);
		pins(m, (v ? DATA : 0) | CLK);
		pins(m, v ? DATA : 0);
	}
	pins(m, CS | CLK | DATA);
}

} // namespace

int main()
{
	// --- b31 behaviour on one machine ---
	{
		Machine m;
		int16_t chunk[32]{};
		uint64_t cycles = 1;
		m.tick(cycles);
		CHECK_EQ(audio_control(m) & (1u << 31), 0u);
		m.write32(SYS_BASE + 0x080, 0x80000080u);	// b31 is read-only
		CHECK_EQ(audio_control(m), 0x80u);
		push_chunk(m, chunk);
		CHECK_EQ(audio_control(m) >> 31, 0u);	// one push: room left
		push_chunk(m, chunk);
		CHECK_EQ(audio_control(m) >> 31, 1u);	// two pushes: full
		push_chunk(m, chunk);			// refused while full
		CHECK_EQ(m.modem().prompt_chunks_refused(), 1u);
		// Steady state: b31 clears at each 4 ms boundary, one push sets it.
		int clears = 0;
		for (int ms = 0; ms < 40; ms++) {
			cycles += CPU_PER_MS;
			m.tick(cycles);
			if (!(audio_control(m) >> 31)) {
				clears++;
				push_chunk(m, chunk);
				CHECK_EQ(audio_control(m) >> 31, 1u);
			}
		}
		CHECK(clears >= 9 && clears <= 10);
	}

	// --- prompt audio through FM transmit to the other radio's FM RX RAM ---
	auto iq = std::make_shared<VirtualRfIqChannel>();
	Machine tx;
	Machine rx;
	tx.attach_iq_channel(iq, 0);
	rx.attach_iq_channel(iq, 1);
	tx.set_iq_enabled(true);
	rx.set_iq_enabled(true);
	fd_write(tx, 0x43, 0x3028);			// FD6818 FM bandwidth
	tx.write32(SYS_BASE + 0x560, 1);		// FM_PTT
	tx.write32(SYS_BASE + 0x080, 0x80);		// prompt path on
	CHECK(tx.fm_tx_active());

	std::vector<int16_t> sent;
	for (int i = 0; i < 8000; i++)
		sent.push_back((int16_t)std::lround(12000.0 * std::sin(2.0 * M_PI * 1200.0 * i / 8000.0)));
	size_t pos = 0;
	std::vector<int16_t> heard;
	uint64_t cycles = 1;
	for (int step = 0; step < 20000 && heard.size() < 12000; step++) {
		cycles += CPU_PER_MS / 10;
		tx.tick(cycles);
		while (pos + 32 <= sent.size() && !(audio_control(tx) >> 31)) {
			push_chunk(tx, sent.data() + pos);
			pos += 32;
		}
		rx.tick(cycles);
		const uint32_t sys_pending = rx.read32(SYS_BASE + 0x398);
		if (sys_pending & (1u << 14)) {
			const uint32_t sw = rx.read32(SYS_BASE + 0x56C) & 3u;
			CHECK(sw == 1 || sw == 2);
			for (uint32_t i = 0; i < 256; i++) {
				const uint32_t a = Machine::MODEM_RAM_BASE + 0x4E0 + (sw - 1) * 512 + 2 * i;
				heard.push_back((int16_t)(uint16_t)(rx.read8(a) << 8 | rx.read8(a + 1)));
			}
			rx.write32(SYS_BASE + 0x3A0, 1u << 14);
		}
	}
	CHECK_EQ(pos, sent.size());
	CHECK(tx.modem().prompt_chunks_played() >= sent.size() / 32);
	// Find the first sent sample in what was heard and compare the run.
	size_t start = heard.size();
	for (size_t i = 0; i + 1 < heard.size(); i++) {
		if (std::abs(heard[i] - sent[1]) <= 2 && std::abs(heard[i + 1] - sent[2]) <= 2 &&
		    std::abs(heard[i - (i ? 1 : 0)] - sent[0]) <= 2) {
			start = i - 1;
			break;
		}
	}
	CHECK(start < heard.size());
	CHECK(start + sent.size() <= heard.size());
	int worst = 0;
	for (size_t i = 0; i < sent.size(); i++) worst = std::max(worst, std::abs(heard[start + i] - sent[i]));
	std::fprintf(stderr, "prompt fifo: %zu samples, latency %zu samples, worst error %d\n", sent.size(), start, worst);
	CHECK(worst <= 2);
	return 0;
}
