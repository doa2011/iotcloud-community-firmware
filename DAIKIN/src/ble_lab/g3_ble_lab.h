#pragma once
#include "../../include/g3_miot.h"
#include "g3_miot_sdk.h"
bool g3BleLabEnable(bool enabled);
void g3BleLabPoll(bool permitted, bool reclaim, const g3miot::Snapshot &sample);
bool g3BleLabRequested();
bool g3BleLabReady();
bool g3BleLabAdvertising();
bool g3BleLabMemorySettled();
const char *g3BleLabLifecycle();
int g3BleLabError();
unsigned g3BleLabStarts();
unsigned g3BleLabStops();
unsigned g3BleLabHeapBeforeStart();
unsigned g3BleLabHeapAfterStart();
unsigned g3BleLabHeapBeforeStop();
unsigned g3BleLabHeapAfterStop();
unsigned g3BleLabHostStackFree();
