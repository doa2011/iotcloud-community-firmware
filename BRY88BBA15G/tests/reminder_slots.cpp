#include "screen_reminder_slots.h"
#include <cassert>
#include <cstdio>
#include <cstring>

int main(){
  ScreenReminderSchedule sparse;
  ScreenReminderNotices notices;
  reminder_schedule fixed={};
  assert(sparse.rules.count()==0&&notices.payloadBytes()==0);
  assert(sizeof(sparse)+sizeof(notices)<sizeof(fixed)+sizeof(reminder_notice)*REMINDER_MAX-12000);
  fixed.timezone=sparse.timezone=480;
  const uint32_t start=1760000000u;
  for(unsigned i=0;i<REMINDER_MAX;++i){
    reminder_rule rule={};rule.id=i+1;rule.enabled=true;rule.epoch=start+2+i;
    rule.kind=i%3;rule.days=127;rule.minute=((start+480*60)%86400)/60+1;
    strcpy(rule.title,"test");strcpy(rule.text,"body");
    assert(sparse.rules.set(i,rule));fixed.rules[i]=rule;
    reminder_notice notice={};notice.id=i+1;assert(notices.set(i,notice));
  }
  assert(sparse.rules.count()==REMINDER_MAX&&notices.count()==REMINDER_MAX);
  auto compare=[&](uint32_t now,bool valid){
    uint32_t a[REMINDER_MAX]={},b[REMINDER_MAX]={};
    unsigned n=reminder_due(&fixed,now,valid,a),m=sparse.due(now,valid,b);
    assert(n==m&&!memcmp(a,b,n*sizeof(uint32_t)));
    assert(fixed.cursor==sparse.cursor&&fixed.started==sparse.started);
    for(unsigned i=0;i<REMINDER_MAX;i++)assert(fixed.rules[i].last_fire==sparse.rules[i].last_fire);
  };
  compare(start-3,false);compare(start,true);
  for(unsigned t=1;t<=90;t++)compare(start+t,true);
  compare(start+1000,true);compare(start+999,true);
  compare(start+1001,false);compare(start+1020,true);
  for(unsigned i=0;i<REMINDER_MAX;i++){sparse.rules.erase(i);notices.erase(i);}
  assert(!sparse.rules.count()&&!notices.payloadBytes()&&!sparse.rules[0].id);
  std::printf("Sparse reminder parity; empty static saving %zu bytes (host ABI)\n",sizeof(fixed)+sizeof(reminder_notice)*REMINDER_MAX-sizeof(sparse)-sizeof(notices));
}
