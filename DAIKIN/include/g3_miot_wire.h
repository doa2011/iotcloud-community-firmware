#pragma once
#include "g3_miot_port.h"

// Encrypted MIoT-Spec v2 endpoint on the authorized port's serialized owner.
// The port must verify registration and the peer session before supplying keys;
// AG2/GATT framing and radio ownership stay with the port.
namespace g3miot {
class WireSession {
  Runtime &runtime_;
  uint8_t keys_[40]={};
  uint32_t connection_=0,tx_=0,epoch_=0;
  uint16_t lastRx_=0;
  bool active_=false,received_=false;
  bool permitted();
  int seal(const uint8_t *plain,size_t len,uint8_t *out,size_t cap);
public:
  explicit WireSession(Runtime &runtime):runtime_(runtime){}
  ~WireSession(){reset();}
  WireSession(const WireSession&)=delete;
  WireSession& operator=(const WireSession&)=delete;
  // Call once per freshly verified authentication, never on each request.
  bool open(uint32_t connection,const uint8_t *keys,size_t len);
  void reset();
  // Input/output are complete encrypted k61 payloads (after/before AG2).
  // Only read-only GET and version exchange are accepted.
  int receive(uint32_t connection,const uint8_t *in,size_t len,uint8_t *out,size_t cap);
  int report(uint16_t tid,uint16_t siid,uint16_t piid,Value value,uint8_t *out,size_t cap);
};
}
