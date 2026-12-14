#include "screen_relay_retire.h"
#include <cassert>
int main(){
  ScreenRelayLifetime life;
  assert(!life.idleReady(100,true));
  assert(!life.idleReady(1099,true));
  assert(life.idleReady(1100,true)); // queue failure: still retryable
  assert(!life.retiring()&&!life.canReap());
  assert(life.idleReady(1200,true));
  life.queuedRetire();assert(life.retiring()&&!life.canReap());
  assert(!life.idleReady(1500,true));life.workerFinished();assert(life.canReap());
  life.reset();assert(!life.retiring()&&!life.canReap());
  assert(!life.idleReady(2000,true));assert(!life.idleReady(2999,false));
  assert(!life.idleReady(3000,true));assert(life.idleReady(4000,true));
  life.reset();assert(!life.idleReady(UINT32_MAX-500,true));assert(life.idleReady(499,true));
}
