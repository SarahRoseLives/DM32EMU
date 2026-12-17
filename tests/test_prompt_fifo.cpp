// SPDX-License-Identifier: MIT
// The HR_C7000 prompt FIFO (modem-hrc7000.md 8.4): 64-byte chunks to
// 0x16000980, two halves, AUDIO_CONTROL b31 full, a 4 ms drain.
#include "machine.hpp"

#include "test_util.hpp"

#include <cstdint>

namespace {

constexpr uint32_t SYS_BASE = 0x11000000;
constexpr uint64_t CPU_PER_MS = 168000;	// 168 MHz CPU clock

uint32_t audio_control(Machine &m) { return m.read32(SYS_BASE + 0x080); }

void push_chunk(Machine &m, const int16_t *s)
{
	for (uint32_t i = 0; i < 32; i++) {
		m.write8(Machine::MODEM_RAM_BASE + 0x980 + 2 * i, (uint8_t)s[i]);
		m.write8(Machine::MODEM_RAM_BASE + 0x980 + 2 * i + 1, (uint8_t)((uint16_t)s[i] >> 8));
	}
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

		return 0;
}
