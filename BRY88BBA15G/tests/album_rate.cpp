#include "screen_album_rate.h"
#include <cassert>

int main() {
  assert(screenAlbumRateChangeAllowed(false, false));
  assert(!screenAlbumRateChangeAllowed(true, false));
  assert(!screenAlbumRateChangeAllowed(false, true));
  assert(!screenAlbumRateChangeAllowed(true, true));
}
