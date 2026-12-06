#pragma once
#include <atomic>

// Serial baud negotiation and HTTP JPEG uploads share one exclusive owner.
class screen_transport_gate {
 public:
  bool acquire() {
    bool expected = false;
    return busy_.compare_exchange_strong(expected, true,
        std::memory_order_acq_rel, std::memory_order_acquire);
  }
  void release() { busy_.store(false, std::memory_order_release); }
  bool busy() const { return busy_.load(std::memory_order_acquire); }
 private:
  std::atomic<bool> busy_{false};
};
