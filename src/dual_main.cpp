// SPDX-License-Identifier: MIT
// dm32dual: two emulated radios on one virtual RF channel, each with UART0
// bridged to its own localhost TCP port. Based on tests/test_firmware_dual_rf.
#include "cpu.hpp"
#include "codec_backup.hpp"
#include "firmware.hpp"
#include "machine.hpp"
#include "rf_channel.hpp"
#include "uart_bridge.hpp"

#include <cinttypes>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace {

volatile std::sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }

void usage(const char *argv0)
{
	std::fprintf(stderr,
		"usage: %s FIRMWARE --tcp-a PORT --tcp-b PORT [options]\n"
		"\n"
		"Two radios (A = RF id 0, B = RF id 1) on one virtual IQ channel.\n"
		"\n"
		"  --firmware-b FILE    a different image for radio B\n"
		"  --data-backup-a FILE codeplug / data backup for radio A\n"
		"  --data-backup-b FILE codeplug / data backup for radio B\n"
		"  --codec-backup FILE  codec slot for both radios\n"
		"  --dmr-id-a ID / --dmr-id-b ID\n"
		"  --steps N            instruction budget per radio (default: run until killed)\n"
		"  --stats-every S      print RF channel and prompt FIFO counters every S emulated seconds\n"
		"  --symbols FILE       ELF with the firmware's symbols (for the idle skip)\n"
		"  --mic-tone           keep the emulator's 1 kHz test tone as the idle microphone (default: silence)\n"
		"  --tx-audio FILE      append radio A's FM modulating audio (s16le, 8 kHz) to FILE\n"
		"  --no-idle-skip       do not fast-forward the FreeRTOS idle loop\n",
		argv0);
}

uint64_t parse_u64(const char *s)
{
	char *end = nullptr;
	const unsigned long long v = std::strtoull(s, &end, 0);
	if (!end || *end) {
		std::fprintf(stderr, "bad number: %s\n", s);
		std::exit(2);
	}
	return (uint64_t)v;
}

struct Radio {
	const char *name;
	Machine machine;
	std::unique_ptr<Cpu> cpu;
	UartBridge bridge;
	uint64_t last_io = 0;
	uint64_t steps = 0;
};

bool setup(Radio &r, const std::string &firmware, const std::string &data, const std::string &codec,
	   uint32_t dmr_id, int port, bool idle_skip, const std::string &symbols)
{
	std::string err;
	r.machine.set_uart_echo(false);
	if (!data.empty()) {
		std::vector<uint8_t> image;
		uint32_t offset = 0;
		if (!load_data_backup(data, image, offset, err) || !r.machine.install_data_flash(image, offset, err)) {
			std::fprintf(stderr, "%s: data backup: %s\n", r.name, err.c_str());
			return false;
		}
	}
	if (dmr_id && !r.machine.set_dmr_id(dmr_id, err)) {
		std::fprintf(stderr, "%s: dmr id: %s\n", r.name, err.c_str());
		return false;
	}
	FirmwareInfo info;
	if (!load_firmware(r.machine, firmware, info, err)) {
		std::fprintf(stderr, "%s: firmware: %s\n", r.name, err.c_str());
		return false;
	}
	if (!codec.empty()) {
		std::vector<uint8_t> slot;
		CodecBackupInfo ci;
		if (!build_codec_slot(codec, slot, ci, err) || !r.machine.install_codec_slot(slot, err)) {
			std::fprintf(stderr, "%s: codec: %s\n", r.name, err.c_str());
			return false;
		}
	}
	r.cpu = std::make_unique<Cpu>(r.machine);
	r.cpu->reset(info.entry);
	if (idle_skip) {
		uint32_t lo = 0, hi = 0;
		if (find_function_range(symbols.empty() ? firmware : symbols, "prvIdleTask", lo, hi)) {
			r.cpu->set_idle_range(lo, hi);
			std::fprintf(stderr, "%s: idle skip 0x%08x-0x%08x\n", r.name, lo, hi);
		}
	}
	std::string binfo;
	if (!r.bridge.open_tcp((uint16_t)port, binfo, err)) {
		std::fprintf(stderr, "%s: uart tcp: %s\n", r.name, err.c_str());
		return false;
	}
	r.machine.set_uart_tx_sink([&r](uint8_t b) { r.bridge.write_byte(b); });
	std::fprintf(stderr, "%s: %s, uart tcp %s\n", r.name, firmware.c_str(), binfo.c_str());
	return true;
}

} // namespace

int main(int argc, char **argv)
{
	std::string fw_a, fw_b, data_a, data_b, codec, symbols, tx_audio;
	uint32_t id_a = 0, id_b = 0;
	int port_a = -1, port_b = -1;
	uint64_t max_steps = UINT64_MAX;
	double stats_every = 0;
	bool idle_skip = true;
	bool mic_tone = false;
	for (int i = 1; i < argc; i++) {
		const std::string a = argv[i];
		auto next = [&]() -> const char * {
			if (i + 1 >= argc) { usage(argv[0]); std::exit(2); }
			return argv[++i];
		};
		if (a == "-h" || a == "--help") { usage(argv[0]); return 0; }
		else if (a == "--tcp-a") port_a = (int)parse_u64(next());
		else if (a == "--tcp-b") port_b = (int)parse_u64(next());
		else if (a == "--firmware-b") fw_b = next();
		else if (a == "--data-backup-a") data_a = next();
		else if (a == "--data-backup-b") data_b = next();
		else if (a == "--codec-backup") codec = next();
		else if (a == "--dmr-id-a") id_a = (uint32_t)parse_u64(next());
		else if (a == "--dmr-id-b") id_b = (uint32_t)parse_u64(next());
		else if (a == "--steps") max_steps = parse_u64(next());
		else if (a == "--stats-every") stats_every = std::atof(next());
		else if (a == "--no-idle-skip") idle_skip = false;
		else if (a == "--symbols") symbols = next();
		else if (a == "--tx-audio") tx_audio = next();
		else if (a == "--mic-tone") mic_tone = true;
		else if (!a.empty() && a[0] == '-') { std::fprintf(stderr, "unknown option: %s\n", a.c_str()); return 2; }
		else if (fw_a.empty()) fw_a = a;
		else { std::fprintf(stderr, "unexpected argument: %s\n", a.c_str()); return 2; }
	}
	if (fw_a.empty() || port_a < 0 || port_b < 0) { usage(argv[0]); return 2; }
	if (fw_b.empty()) fw_b = fw_a;

	Radio ra, rb;
	ra.name = "A";
	rb.name = "B";
	if (!setup(ra, fw_a, data_a, codec, id_a, port_a, idle_skip, symbols) ||
	    !setup(rb, fw_b, data_b, codec, id_b, port_b, idle_skip, symbols))
		return 1;

	// Silence, not a 1 kHz tone, while the firmware keys up before it routes the
	// prompt FIFO: a real muted or quiet microphone, and the tone would be
	// 30-70x the packet audio at the receiver.
	ra.machine.set_mic_test_tone(mic_tone);
	rb.machine.set_mic_test_tone(mic_tone);

	auto iq = std::make_shared<VirtualRfIqChannel>();
	ra.machine.attach_iq_channel(iq, 0);
	rb.machine.attach_iq_channel(iq, 1);
	ra.machine.set_iq_enabled(true);
	rb.machine.set_iq_enabled(true);

	std::FILE *tx_audio_f = tx_audio.empty() ? nullptr : std::fopen(tx_audio.c_str(), "ab");
	uint64_t tap_prompt = 0, tap_other = 0;
	ra.machine.set_fm_tx_tap([&](const int16_t *s, size_t n, bool prompt) {
		(prompt ? tap_prompt : tap_other) += n;
		if (tx_audio_f) {
			std::fwrite(s, sizeof(int16_t), n, tx_audio_f);
			std::fflush(tx_audio_f);
		}
	});

	std::signal(SIGINT, on_signal);
	std::signal(SIGTERM, on_signal);

	// Keep the two CPUs within a few microseconds of each other in emulated
	// time: always step the one that is behind (the idle skip moves a CPU's
	// clock forward in jumps).
	const uint64_t stats_cycles = (uint64_t)(stats_every * 168e6);
	uint64_t next_stats = stats_cycles;
	Radio *radios[2] = {&ra, &rb};
	int rc = 0;
	while (!g_stop && (ra.steps < max_steps || rb.steps < max_steps)) {
		Radio &r = ra.cpu->cycles() <= rb.cpu->cycles() ? ra : rb;
		if (r.bridge.active() && r.cpu->cycles() - r.last_io >= 16384) {
			r.last_io = r.cpu->cycles();
			r.bridge.poll(r.machine);
		}
		try {
			for (int k = 0; k < 64; k++, r.steps++) {
				r.cpu->step();
				if ((r.steps & 0x3FFu) == 0) r.machine.tick(r.cpu->cycles());
			}
		} catch (const CpuFault &f) {
			std::fprintf(stderr, "\n%s: CPU fault: %s\n", r.name, f.what());
			r.cpu->dump(stderr);
			rc = 1;
			break;
		}
		if (stats_cycles && std::min(ra.cpu->cycles(), rb.cpu->cycles()) >= next_stats) {
			next_stats += stats_cycles;
			std::fprintf(stderr, "[t=%.1fs] rf sent=%" PRIu64 " delivered=%" PRIu64 " dropped=%" PRIu64,
				     (double)std::min(ra.cpu->cycles(), rb.cpu->cycles()) / 168e6,
				     iq->transmitted_samples(), iq->delivered_samples(), iq->dropped_blocks());
			for (Radio *p : radios) {
				const HrC7000Modem &m = p->machine.modem();
				std::fprintf(stderr, " | %s fifo push=%" PRIu64 " refused=%" PRIu64 " played=%" PRIu64
					     " fm_tx=%d", p->name, m.prompt_chunks_pushed(), m.prompt_chunks_refused(),
					     m.prompt_chunks_played(), (int)p->machine.fm_tx_active());
			}
			std::fprintf(stderr, " | A tx audio prompt=%" PRIu64 " other=%" PRIu64 "\n", tap_prompt, tap_other);
		}
	}
	std::fprintf(stderr, "dm32dual: stopped, A %" PRIu64 " steps, B %" PRIu64 " steps\n", ra.steps, rb.steps);
	return rc;
}
