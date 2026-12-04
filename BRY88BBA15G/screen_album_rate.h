#pragma once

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
