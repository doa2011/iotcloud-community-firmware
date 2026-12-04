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
  assert(gate.acquire()); // The waiting owner can proceed after the lease.
  gate.release();
}
