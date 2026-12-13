#include "g3_ble_sample.h"
#include "firmware_identity.h"
#include <assert.h>
#include <string.h>
int main(){
  auto all=g3ble::encode(-5.25f,45.67f,812,90);
  const uint8_t expected[]={1,15,0xf3,0xfd,0xd7,0x11,0x2c,0x03,90};
  assert(!memcmp(all.bytes,expected,sizeof(expected)));
  auto stale=g3ble::encode(NAN,NAN,NAN,NAN);
  assert(stale.bytes[0]==1&&stale.bytes[1]==0);
  for(unsigned i=2;i<sizeof(stale.bytes);++i)assert(stale.bytes[i]==0);
  auto invalid=g3ble::encode(100,-1,-1,101);
  assert(invalid.bytes[1]==0);
  auto edge=g3ble::encode(85,100,65535,0);
  assert(edge.bytes[1]==15&&edge.bytes[6]==255&&edge.bytes[7]==255);
  const daikin::FirmwareIdentity lab={"BRY88BBA15G","PHICOMM-DAIKIN-1:mi-home"};
  const daikin::FirmwareIdentity full={"BRY88BBA15G","PHICOMM-DAIKIN-1:full"};
  const char project[32]="DAIKIN";
  uint8_t image[daikin::firmwarePrefixSize]={0xe9};
  const uint8_t descriptor[]={0x32,0x54,0xcd,0xab};
  memcpy(image+daikin::firmwareDescriptorOffset,descriptor,4);
  memcpy(image+daikin::firmwareProjectOffset,project,32);
  memcpy(image+daikin::firmwareIdentityOffset,&lab,sizeof(lab));
  assert(daikin::matchingFirmwarePrefix(image,sizeof(image),lab,project));
  assert(!daikin::matchingFirmwarePrefix(image,sizeof(image),full,project));
  memcpy(image+daikin::firmwareIdentityOffset,&full,sizeof(full));
  assert(!daikin::matchingFirmwarePrefix(image,sizeof(image),lab,project));
}
