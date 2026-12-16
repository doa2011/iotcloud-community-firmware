#pragma once
#include "g3_miot_port.h"
#include "miot_ble/miot_beacon.h"

namespace g3miot {
// All values and IDs are from the authorized product export. The port owns
// the identity, verifies binding, and reserves a durable nonreusable counter
// before any encrypted frame is emitted (including across device reboot).
using ReserveCounter=bool (*)(void *,uint32_t &);
int encodeBeacon(Runtime &runtime,const miot_beacon_cfg_t &identity,
                 uint16_t objectId,Value value,bool includeMac,ReserveCounter reserve,void *context,
                 uint8_t *out,size_t cap);
}
