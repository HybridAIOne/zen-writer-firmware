// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from rmt_pulse.c of LilyGo-EPD47 (GPL-3.0); see THIRD_PARTY_NOTICES.md.
//
// CKV pulses for the LilyGo T5 4.7" S3, replacing rmt_pulse.c of LilyGo-EPD47.
//
// LilyGo's IDF-5 port builds each pulse in a local variable and hands it to rmt_transmit(),
// which sends asynchronously; with wait = false (every row output and every skipped row) the
// function returns and the stack slot is reused before the RMT has read it. Pulses then come
// out with wrong lengths or not at all, the gate driver loses rows, and an update lands in the
// wrong rows of the panel: typed letters a few rows too high, a menu drawn a second time at
// half height (seen on the device, 2026-12-14). Here the symbols live in a ring that is longer
// than the transmit queue, so a queued pulse is never overwritten.
//
// The library's rmt_pulse.c is not linked: these are all of its symbols, so the linker never
// pulls that member out of the library archive.
#if defined(BOARD_LILYGO_T5_47_S3)
#include <driver/rmt_encoder.h>
#include <driver/rmt_tx.h>
#include <freertos/FreeRTOS.h>
#include "rmt_pulse.h"

#define QUEUE_DEPTH 4
// rmt_transmit() blocks while QUEUE_DEPTH transfers are pending, so at most QUEUE_DEPTH + 1
// symbols are in use at any time; twice that leaves room.
#define RING 16

static rmt_channel_handle_t channel = NULL;
static rmt_encoder_handle_t encoder = NULL;
static rmt_symbol_word_t ring[RING];
static unsigned next = 0;

void rmt_pulse_init(gpio_num_t pin) {
  rmt_tx_channel_config_t config = {
      .gpio_num = pin,
      .clk_src = RMT_CLK_SRC_DEFAULT,
      .resolution_hz = 10 * 1000 * 1000,  // 0.1 us ticks, as the panel code expects
      .mem_block_symbols = 64,
      .trans_queue_depth = QUEUE_DEPTH,
  };
  ESP_ERROR_CHECK(rmt_new_tx_channel(&config, &channel));
  rmt_copy_encoder_config_t encoderConfig = {};
  ESP_ERROR_CHECK(rmt_new_copy_encoder(&encoderConfig, &encoder));
  ESP_ERROR_CHECK(rmt_enable(channel));
}

void IRAM_ATTR pulse_ckv_ticks(uint16_t high_time_ticks, uint16_t low_time_ticks, bool wait) {
  rmt_symbol_word_t *symbol = &ring[next];
  next = (next + 1) % RING;
  symbol->level0 = 1;
  symbol->duration0 = high_time_ticks > 0 ? high_time_ticks : low_time_ticks;
  symbol->level1 = 0;
  symbol->duration1 = high_time_ticks > 0 && low_time_ticks > 0 ? low_time_ticks : 1;
  rmt_transmit_config_t tx = {.loop_count = 0};
  rmt_transmit(channel, encoder, symbol, sizeof(*symbol), &tx);
  if (wait) rmt_tx_wait_all_done(channel, portMAX_DELAY);
}

void IRAM_ATTR pulse_ckv_us(uint16_t high_time_us, uint16_t low_time_us, bool wait) {
  pulse_ckv_ticks(10 * high_time_us, 10 * low_time_us, wait);
}

bool IRAM_ATTR rmt_busy() { return rmt_tx_wait_all_done(channel, 0) != ESP_OK; }

// The panel code latches a new row and only then starts that row's CKV pulse, without
// waiting for the previous one: the legacy RMT driver blocked a new transmit until the last
// one was done, the IDF-5 queue does not. A row latched while the previous row's pulse is
// still high cuts that pulse short, and at the edges of an updated band thin lines stayed
// behind (seen on the device, 2026-12-14). epd_t5s3.cpp calls this before every row.
void ckv_wait_idle(void) { rmt_tx_wait_all_done(channel, portMAX_DELAY); }

#endif  // BOARD_LILYGO_T5_47_S3
