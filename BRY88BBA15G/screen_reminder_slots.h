#pragma once
#include <memory>
#include <new>
#include <utility>
extern "C" {
#include "protocol/services.h"
}

// Retain fixed public slot indices and limits, but only allocate live records.
// All mutations are serialized by the application owner. An empty read never
// allocates; explicit edit/set reports allocation failure before any mutation.
template<class T, unsigned N> class ScreenSlots {
  std::unique_ptr<T> slots_[N];
public:
  const T &operator[](unsigned i) const {
    static const T empty={};
    return i<N && slots_[i] ? *slots_[i] : empty;
  }
  T *get(unsigned i) { return i<N ? slots_[i].get() : nullptr; }
  T *ensure(unsigned i) {
    if(i>=N)return nullptr;
    if(!slots_[i])slots_[i].reset(new(std::nothrow) T{});
    return slots_[i].get();
  }
  bool set(unsigned i,const T &value) {
    auto *slot=ensure(i);
    if(!slot)return false;
    *slot=value;
    return true;
  }
  void erase(unsigned i) { if(i<N)slots_[i].reset(); }
  unsigned count() const {
    unsigned n=0;for(const auto &slot:slots_)if(slot)++n;return n;
  }
  size_t payloadBytes() const { return count()*sizeof(T); }
};
using ScreenReminderNotices=ScreenSlots<reminder_notice,REMINDER_MAX>;
struct ScreenReminderSchedule {
  uint32_t cursor=0;
  bool started=false;
  int16_t timezone=0;
  uint8_t wake=0;
  ScreenSlots<reminder_rule,REMINDER_MAX> rules;
  // Keep the pinned cross-MCU protocol source untouched. This sparse owner
  // mirrors its evaluator and is tested against reminder_due().
  static bool ruleDue(reminder_rule &r,int16_t tz,uint32_t before,uint32_t now) {
    if(!r.enabled||!reminder_validate(&r))return false;
    uint32_t due=r.epoch;
    if(r.kind!=REM_ONCE){
      int64_t local=int64_t(now)+tz*60;
      int64_t day=local/86400;
      unsigned weekday=unsigned((day+3)%7);
      if(r.kind==REM_WEEKLY&&!(r.days&(1u<<weekday)))return false;
      int64_t epoch=day*86400+r.minute*60-tz*60;
      if(epoch<0||epoch>UINT32_MAX)return false;
      due=uint32_t(epoch);
    }
    if(due<=before||due>now||due<=r.last_fire)return false;
    r.last_fire=due;return true;
  }
  unsigned due(uint32_t now,bool valid,uint32_t ids[REMINDER_MAX]) {
    if(!valid||now<1700000000u){started=false;return 0;}
    if(!started){started=true;cursor=now;return 0;}
    uint32_t before=cursor,delta=now-cursor;
    if(!delta)return 0;
    cursor=now;
    if(delta>90)return 0;
    unsigned count=0;
    for(unsigned i=0;i<REMINDER_MAX;i++){
      auto *r=rules.get(i);
      if(r&&ruleDue(*r,timezone,before,now))ids[count++]=r->id;
    }
    return count;
  }
};
