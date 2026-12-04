#pragma once

// UART baud changes must never overlap an in-flight JPEG batch or command.
static inline bool screenAlbumRateChangeAllowed(bool requestPending,
                                                bool jpegBusy) {
  return !requestPending && !jpegBusy;
}
