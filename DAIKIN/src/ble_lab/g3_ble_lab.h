#pragma once
#include "../../include/g3_ble_sample.h"
bool g3BleLabEnable(bool enabled);
void g3BleLabPoll(bool permitted, const g3ble::Sample &sample);
bool g3BleLabRequested();
bool g3BleLabReady();
bool g3BleLabAdvertising();
int g3BleLabError();
