#pragma once
#include <stdint.h>

// The first album rate is always the MCU/ESP32 maximum. Each rate gets one
// initial attempt plus three retries before advancing to the next safe rate.
static const uint32_t SCREEN_ALBUM_RATE_STEPS[] = {
    921600u, 460800u, 230400u, 115200u
};
static const unsigned SCREEN_ALBUM_RATE_STEP_COUNT =
    sizeof(SCREEN_ALBUM_RATE_STEPS) / sizeof(SCREEN_ALBUM_RATE_STEPS[0]);
static const unsigned SCREEN_ALBUM_RATE_RETRIES = 3;
static const uint32_t SCREEN_ALBUM_RATE_RETRY_DELAY_MS = 3000u;

struct screen_album_rate_state {
  bool negotiating = false;
  bool ready = false;
  unsigned index = 0;
  unsigned attempts = 0;
  uint32_t target = 0;
  uint32_t retry_at = 0;
};

static inline void screenAlbumRateBegin(screen_album_rate_state &state,
                                        uint32_t now) {
  state.negotiating = true;
  state.ready = false;
  state.index = 0;
  state.attempts = 0;
  state.target = SCREEN_ALBUM_RATE_STEPS[0];
  state.retry_at = now;
}

static inline bool screenAlbumRateDue(const screen_album_rate_state &state,
                                      uint32_t now) {
  return state.negotiating &&
         static_cast<int32_t>(now - state.retry_at) >= 0;
}

static inline void screenAlbumRateAttempt(screen_album_rate_state &state) {
  if (state.negotiating && state.target != 115200u)
    ++state.attempts;
}

static inline void screenAlbumRateFailed(screen_album_rate_state &state,
                                         uint32_t now) {
  if (!state.negotiating) return;
  // attempts includes the initial attempt: 4 failures means 3 retries used.
  if (state.attempts >= SCREEN_ALBUM_RATE_RETRIES + 1u) {
    if (state.index + 1u < SCREEN_ALBUM_RATE_STEP_COUNT)
      ++state.index;
    state.attempts = 0;
  }
  state.target = SCREEN_ALBUM_RATE_STEPS[state.index];
  state.retry_at = now + SCREEN_ALBUM_RATE_RETRY_DELAY_MS;
}

static inline void screenAlbumRateSuccess(screen_album_rate_state &state) {
  state.negotiating = false;
  state.ready = true;
  state.target = 0;
  state.retry_at = 0;
}

static inline void screenAlbumRateEnd(screen_album_rate_state &state) {
  state.negotiating = false;
  state.ready = false;
  state.index = 0;
  state.attempts = 0;
  state.target = 0;
  state.retry_at = 0;
}

// UART baud changes must never overlap an in-flight JPEG batch or command.
static inline bool screenAlbumRateChangeAllowed(bool requestPending,
                                                bool jpegBusy) {
  return !requestPending && !jpegBusy;
}

static inline bool screenMediaMayFallback(bool baudLease, bool transportBusy) {
  // A baud handshake owns the gate and must be allowed to time out. An HTTP
  // JPEG owner, however, must finish or fail before UART is forced to 115200.
  return baudLease || !transportBusy;
}
