#pragma once
#include "../../include/g3_miot_port.h"

// Main G3/UART owner calls these nonblocking functions. The SDK worker owns
// Runtime and Port. Public firmware reports unavailable, never fake binding.
namespace g3sdk {
bool selected();
bool available();
bool enable(bool enabled);
bool requested();
bool pair();
void poll(bool permitted,const g3miot::Snapshot &sample);
g3miot::Status status();
unsigned starts();
unsigned stops();
unsigned heapBeforeStart();
unsigned heapAfterStart();
unsigned heapBeforeStop();
unsigned heapAfterStop();
unsigned stackFree();
}
