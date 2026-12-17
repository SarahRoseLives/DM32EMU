// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sarah Rose
#pragma once

#include "elf.hpp"
#include "c4fm_frontend.hpp"
#include "dmr_burst.hpp"
#include "rf_frontend.hpp"
#include "hr_c7000_modem.hpp"
#include "packet_frontend.hpp"
#include "rf_channel.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

class Machine {
public:
	struct GpsFix {
		bool valid = false;
		double latitude = 0.0;
		double longitude = 0.0;
		double altitude_m = 0.0;
		double speed_mps = 0.0;
		double course_deg = 0.0;
		uint8_t satellites = 8;
	};

	static constexpr uint32_t FLASH_BASE = 0x03000000;
	static constexpr uint32_t FLASH_SIZE = 0x00100000;
	static constexpr uint32_t APP_BASE = 0x0300C000;
	static constexpr uint32_t RAM_SIZE = 0x00058000;
	static constexpr uint32_t SYS_SRAM_BASE = 0x18000000;
	static constexpr uint32_t SYS_SRAM_SIZE = 0x00008000;
	static constexpr uint32_t MODEM_RAM_BASE = 0x16000000;
	static constexpr uint32_t MODEM_RAM_SIZE = 0x00010000;

	Machine();
	~Machine();

	void reset();
	bool load_elf_image(const ElfImage &image, std::string &err);
	bool load_bin(const std::vector<uint8_t> &image, uint32_t base, std::string &err);
	bool load_data_flash(const std::string &path, std::string &err);
	bool install_codec_slot(const std::vector<uint8_t> &slot, std::string &err);
	bool install_data_flash(const std::vector<uint8_t> &data, uint32_t offset, std::string &err);
	bool set_dmr_id(uint32_t id, std::string &err);
	uint32_t dmr_id() const;

	uint8_t read8(uint32_t addr);
	uint16_t read16(uint32_t addr);
	uint32_t read32(uint32_t addr);
	void write8(uint32_t addr, uint8_t value);
	void write16(uint32_t addr, uint16_t value);
	void write32(uint32_t addr, uint32_t value);

	void set_uart_echo(bool on) { uart_echo_ = on; }
	void set_verbose(bool on) { verbose_ = on; }
	void set_trace_uart(bool on) { trace_uart_ = on; }
	bool set_key(const std::string &name, bool pressed, std::string &err);
	void set_uart_tx_sink(std::function<void(uint8_t)> sink) { uart_tx_sink_ = std::move(sink); }
	void feed_uart(int idx, uint8_t b) { uart_push_rx(idx, b); }
	uint8_t peek8(uint32_t addr) const;

	void tick(uint64_t cycles);
	uint64_t cpu_cycles_to_next_timer(uint64_t cycles) const;

	void attach_iq_channel(std::shared_ptr<VirtualRfIqChannel> channel, uint8_t id);
	void detach_iq_channel();
	void set_dmr_timeslot(uint8_t ts) { modem_.set_timeslot(ts); }
	uint16_t fd_state() const { return fd_.state; }
	uint16_t fd_bandwidth() const { return fd_.bandwidth; }
	uint32_t fd_frequency_hz() const { return fd_.freq_10hz * 10u; }
	bool fm_tx_active() const { return modem_.fm_tx_active(); }
	void inject_baseband_samples(const int16_t *samples, size_t count) { modem_.inject_discriminator_samples(samples, count); }
	void set_iq_enabled(bool on) { iq_enabled_ = on; }
	// Full-scale deviation for prompt FIFO audio on FM transmit. It matches the
	// receive discriminator's full scale (C4fmFrontend, 1800 Hz = 32768), so a
	// sample pushed at the sender comes back with the same value at the
	// receiver's FM RX RAM. A modelling choice, not a measured chip value.
	static constexpr uint32_t PROMPT_TX_DEVIATION_HZ = 1800;
	// Every block of 8 kHz audio that modulates FM transmit; prompt = from the prompt FIFO.
	using FmTxTap = std::function<void(const int16_t *, size_t, bool prompt)>;
	void set_fm_tx_tap(FmTxTap tap) { fm_tx_tap_ = std::move(tap); }
	// Without host microphone samples the mic is a 1 kHz test tone (default) or silence.
	void set_mic_test_tone(bool on) { mic_test_tone_ = on; }
	const HrC7000Modem &modem() const { return modem_; }
	bool iq_enabled() const { return iq_enabled_; }
	void set_audio_sink(std::function<void(const int16_t *, size_t)> sink) { audio_sink_ = std::move(sink); }
	void inject_microphone_samples(const int16_t *samples, size_t count);
	void set_gps_fix(const GpsFix &fix) { gps_.fix = fix; }
	bool irq_pending() const { return irq_asserted_; }
	int irq_source() const;
	void clear_irq(int source);

	static constexpr uint32_t DISPLAY_WIDTH = 240;
	static constexpr uint32_t DISPLAY_HEIGHT = 320;

	uint64_t frame_count() const { return frame_count_; }
	uint64_t framebuffer_generation() const { return lcd_generation_; }
	const std::vector<uint16_t> &framebuffer() const { return lcd_.fb; }
	bool save_framebuffer_ppm(const std::string &path, std::string &err) const;
	void dump_uart(std::FILE *out) const;
	void print_state(std::FILE *out) const;

	// For the CPU interrupt entry.
	uint32_t read_vector(uint32_t vector) { return read32(vbr_ + vector * 4); }
	void set_vbr(uint32_t v) { vbr_ = v; }

private:
	std::vector<uint8_t> ram_;
	std::vector<uint8_t> flash_;
	std::vector<uint8_t> sys_sram_;
	std::vector<uint8_t> modem_ram_;
	HrC7000Modem modem_;
	std::shared_ptr<VirtualRfIqChannel> iq_channel_;
	std::unique_ptr<C4fmFrontend> air_;
	std::unique_ptr<PacketFrontend> packet_;
	std::unique_ptr<FmFrontend> fm_;
	std::deque<int16_t> mic_fifo_;
	std::array<uint8_t, 160> speaker_pcm_{};
	size_t speaker_pcm_len_ = 0;
	std::function<void(const int16_t *, size_t)> audio_sink_;
	void speaker_pcm_byte(uint32_t offset, uint8_t value);
	void fill_microphone();
	uint8_t iq_id_ = 0;
	bool iq_enabled_ = false;
	uint64_t rf_sample_time_ = 0;
	uint64_t pcm_next_apb_ = 0;
	uint64_t fm_tx_next_apb_ = 0;
	struct GpsState {
		bool power_on = false;
		uint64_t next_apb = 0;
		GpsFix fix;
	};
	GpsState gps_;
	void gps_tick();
	void prompt_fifo_bytes(uint32_t off, uint32_t bytes);
	FmTxTap fm_tx_tap_;
	bool mic_test_tone_ = true;
	void gps_sentence(const char *body);
	uint32_t pcm_phase_ = 0;
	std::vector<uint8_t> dmr_rx_dibits_;
	uint8_t dmr_seq_ = 0;
	void transmit_dmr(const DmrBurst &burst);
	void receive_dibits(const uint8_t *dibits, size_t count);
	std::vector<uint8_t> data_flash_;
	bool irq_asserted_ = false;

	struct Fd6818 {
		uint16_t regs[128]{};
		uint16_t state = 0;
		uint16_t bandwidth = 0;
		uint32_t freq_10hz = 0;
		bool cs = true;
		bool clk = false;
		bool reading = false;
		bool write_frame = false;
		uint8_t bits = 0;
		uint8_t addr = 0;
		uint16_t value = 0;
		uint16_t read_value = 0;
		uint8_t read_pos = 0;
		bool read_bit = false;
		bool signal = false;
		uint64_t signal_apb = 0;
	};
	Fd6818 fd_;
	void fd_pins();
	uint16_t fd_read_reg(uint8_t reg) const;
	void fd_write_reg(uint8_t reg, uint16_t value);

	std::vector<uint8_t> uart_out_;
	std::function<void(uint8_t)> uart_tx_sink_;
	bool uart_echo_ = true;
	bool verbose_ = false;
	bool trace_uart_ = false;
	std::unordered_set<uint32_t> logged_mmio_;

	uint32_t vbr_ = 0;

	// System / clock block (0x11000000).
	struct {
		uint32_t soft_rstn = 0;
		uint32_t clk_ctrl = 0;
		uint32_t clk_pll = 0;
		uint32_t clk_div = 0;
		uint32_t clk_usb_sdio = 0;
		uint32_t clk_gates = 0;
		uint32_t lcsfc_baudr = 4;
		uint32_t io_diplex0 = 0;
		uint32_t io_diplex1 = 0;
		uint32_t io_diplex2 = 0;
		uint32_t iomgr_ren0 = 0;
		uint32_t iomgr_ren1 = 0;
		uint32_t iomgr_ren2 = 0;
		uint32_t quad_enable = 0;
	} sys_;

	// Cache controller.
	struct {
		uint32_t ctrl = 0;
		uint32_t inv = 0;
		uint32_t region = 0;
	} cache_;

	// PIC (0x17000000).
	struct {
		uint32_t mode = 0, mode1 = 0;
		uint32_t po = 0xFFFFFFFFu, po1 = 0xFFFFFFFFu;
		uint32_t mask = 0xFFFFFFFFu, mask1 = 0xFFFFFFFFu;
		uint32_t vector = 0;
		uint32_t int_st = 0, int_st1 = 0;
		uint32_t level_lo = 0, level_hi = 0;
		uint32_t latched_lo = 0, latched_hi = 0;
	} pic_;

	// GPIO banks A, B, C.
	struct Gpio {
		uint32_t dr = 0, ddr = 0;
		uint32_t inten = 0, intmask = 0, inttype = 0, polarity = 0;
		uint32_t intstatus = 0, eoi = 0, ext = 0, bothedge = 0;
		uint32_t input = 0xFFFFFFFFu;
	};
	std::array<Gpio, 3> gpio_{};
	bool keys_[5][4]{};
	bool side_key1_ = false, side_key2_ = false;
	uint32_t gpio_ext(int bank) const;
	void gpio_apply_outputs(int bank, uint32_t old_dr);
	uint32_t gpio_read(int bank, uint32_t off, uint32_t size);
	void gpio_write(int bank, uint32_t off, uint32_t value, uint32_t size);
	void gpio_set_input(int pin, bool level);

	// DesignWare APB timers (0x14000000).
	struct Timer {
		uint32_t load = 0;
		uint32_t ctrl = 0x4;
		uint64_t start_apb = 0;
		uint64_t periods_done = 0;
		bool irq = false;
	};
	std::array<Timer, 6> timers_{};
	uint64_t apb_cycles_ = 0;
	uint32_t timer_value(int n) const;

	// UARTs.
	struct Uart {
		uint32_t base = 0;
		uint32_t ier = 0;
		uint32_t lcr = 0;
		uint32_t mcr = 0;
		uint32_t fcr = 0;
		uint32_t dll = 1, dlh = 0;
		uint32_t rx_head = 0, rx_tail = 0;
		std::array<uint8_t, 1024> rx{};
		uint32_t irq_source = 0;
		bool host = false;
	};
	std::array<Uart, 4> uarts_{};
	uint32_t uart_read(int idx, uint32_t off, uint32_t size);
	void uart_write(int idx, uint32_t off, uint32_t value, uint32_t size);
	void uart_push_rx(int idx, uint8_t b);

	// SPI NOR data flash on SPI0.
	struct SpiNor {
		bool cs = true;
		uint32_t pos = 0;
		uint32_t addr = 0;
		uint8_t cmd = 0;
		bool wel = false;
		bool reading = false;
		std::array<uint8_t, 8> header{};
	};
	SpiNor nor_;
	uint8_t nor_transfer(uint8_t out);
	void nor_cs(bool selected);

	// SSI master.
	struct Ssi {
		uint32_t ctrlr0 = 0, ctrlr1 = 0, ssi_enr = 0, ser = 0, baudr = 0;
		uint32_t txftlr = 0, rxftlr = 0, imr = 0, dmacr = 0;
		std::array<uint8_t, 256> rx{};
		uint32_t rx_head = 0, rx_tail = 0;
	};
	std::array<Ssi, 4> ssi_{};
	uint32_t ssi_read(int idx, uint32_t off, uint32_t size);
	void ssi_write(int idx, uint32_t off, uint32_t value, uint32_t size);

	// i8080 LCD controller + ST7789.
	struct Lcd {
		uint32_t cfg = 0;
		uint32_t en = 0;
		uint8_t cmd = 0;
		uint8_t params[8]{};
		uint32_t param_count = 0;
		uint32_t x0 = 0, x1 = 239, y0 = 0, y1 = 319;
		uint32_t x = 0, y = 0;
		bool pixel_high = true;
		uint8_t pixel_byte = 0;
		bool invert = false;
		bool display_on = false;
		uint32_t written = 0;
		std::vector<uint16_t> fb;
	};
	Lcd lcd_{};
	uint64_t frame_count_ = 0;
	uint64_t lcd_generation_ = 0;
	uint32_t lcd_read(uint32_t off);
	void lcd_write(uint32_t off, uint32_t value);
	void lcd_command(uint8_t cmd);
	void lcd_data(uint8_t data);
	void lcd_pixel(uint16_t color);

	// Watchdog, ADC, DAC, PWM and modem stubs.
	uint32_t wdt_lock_ = 0, wdt_en_ = 0;
	uint32_t adc_ctrl_ = 0, adc_start_ = 0, adc_data_ab_ = 0, adc_data_cd_ = 0;
	uint32_t dac_pd_ctrl_ = 0, dac_pd_mode_ = 0;
	std::array<uint32_t, 3> dac_data_{};
	uint32_t pwm_cfg_ = 0, pwm_per_ = 0, pwm_fp_ = 0;

	// I2C2 plus the simple RTC model.
	struct {
		uint32_t con = 0, tar = 0, enable = 0, intr_mask = 0;
		uint32_t scl_h = 0, scl_l = 0, tx_tl = 0, rx_tl = 0;
		uint32_t status = 0, enable_status = 1;
		uint32_t data_cmd = 0;
		std::vector<uint8_t> tx_fifo;
		std::vector<uint8_t> rx_fifo;
		uint8_t regs[0x20]{};
		bool read_pending = false;
	} i2c2_;

	uint32_t mmio_read(uint32_t addr, uint32_t size);
	void mmio_write(uint32_t addr, uint32_t value, uint32_t size);
	bool in_range(uint32_t addr, uint32_t size, uint32_t base, uint32_t len) const
	{
		return addr >= base && (uint64_t)addr + size <= (uint64_t)base + len;
	}
	void log_unknown(uint32_t addr, bool write);
	void pic_raise(int source);
	void pic_lower(int source);
	void update_irq();
};
