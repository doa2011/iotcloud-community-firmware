#pragma once
#include <atomic>
#include <stdint.h>

// Only the application owner queues jobs or destroys queues. The worker
// publishes completion only after closing sockets and destroying its buffers.
class ScreenRelayLifetime {
  std::atomic<bool> done_{false};
  bool waiting_=false,retiring_=false;
  uint32_t idleSince_=0;
public:
  bool idleReady(uint32_t now,bool idle) {
    if(retiring_)return false;
    if(!idle){waiting_=false;return false;}
    if(!waiting_){idleSince_=now;waiting_=true;return false;}
    return uint32_t(now-idleSince_)>=1000;
  }
  void queuedRetire(){retiring_=true;}
  bool retiring()const{return retiring_;}
  void workerFinished(){done_.store(true,std::memory_order_release);}
  bool canReap()const{return retiring_&&done_.load(std::memory_order_acquire);}
  void reset(){retiring_=waiting_=false;done_.store(false,std::memory_order_relaxed);}
};
