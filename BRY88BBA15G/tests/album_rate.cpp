#include "screen_album_rate.h"
#include "screen_transport_gate.h"
#include <cassert>

int main() {
  assert(screenAlbumRateChangeAllowed(false, false));
  assert(!screenAlbumRateChangeAllowed(true, false));
  assert(!screenAlbumRateChangeAllowed(false, true));
  assert(!screenAlbumRateChangeAllowed(true, true));
  assert(screenMediaMayFallback(false, false));
  assert(!screenMediaMayFallback(false, true));
  assert(screenMediaMayFallback(true, true));

  screen_transport_gate gate;
  assert(!gate.busy());
  assert(gate.acquire());
  assert(gate.busy());
  assert(!gate.acquire()); // JPEG upload cannot overlap a baud handshake.
  gate.release();
  assert(!gate.busy());
  assert(gate.acquire());
  gate.release();

  // 921600 gets one initial attempt plus three retries.
  screen_album_rate_state rate;
  screenAlbumRateBegin(rate, 100);
  assert(rate.negotiating && !rate.ready);
  assert(rate.target == 921600u && rate.attempts == 0);
  for (unsigned attempt = 1; attempt <= 4; ++attempt) {
    screenAlbumRateAttempt(rate);
    assert(rate.attempts == attempt);
    screenAlbumRateFailed(rate, 1000u * attempt);
    assert(rate.retry_at == 1000u * attempt + SCREEN_ALBUM_RATE_RETRY_DELAY_MS);
    if (attempt < 4) assert(rate.target == 921600u);
  }
  assert(rate.index == 1 && rate.target == 460800u && rate.attempts == 0);
  for (unsigned attempt = 1; attempt <= 4; ++attempt) {
    screenAlbumRateAttempt(rate);
    screenAlbumRateFailed(rate, 10000u + attempt);
  }
  assert(rate.index == 2 && rate.target == 230400u && rate.attempts == 0);
  for (unsigned attempt = 1; attempt <= 4; ++attempt) {
    screenAlbumRateAttempt(rate);
    screenAlbumRateFailed(rate, 20000u + attempt);
  }
  assert(rate.index == 3 && rate.target == 115200u);
  assert(screenAlbumRateDue(rate, rate.retry_at));
  screenAlbumRateSuccess(rate); // Base-rate PONG confirms the final fallback.
  assert(rate.ready && !rate.negotiating && rate.target == 0);
  screenAlbumRateEnd(rate);
  assert(!rate.ready && !rate.negotiating);
}
