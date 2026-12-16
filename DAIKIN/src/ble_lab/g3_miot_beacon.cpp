#include "../../include/g3_miot_beacon.h"

namespace g3miot {
int encodeBeacon(Runtime &runtime,const miot_beacon_cfg_t &identity,
                 uint16_t objectId,Value value,bool includeMac,ReserveCounter reserve,void *context,
                 uint8_t *out,size_t cap){
  if(!runtime.registrationAuthorized()||!identity.pid||!objectId||!reserve||
     !out||cap<24||!representable(value.format,value.number))return -1;
  uint8_t keyBits=0,macBits=0;
  for(uint8_t a:identity.beacon_key)keyBits|=a;
  for(uint8_t a:identity.mac_air)macBits|=a;
  if(!keyBits||!macBits)return -1;
  uint8_t obj[7]={};size_t n=0;
  switch(value.format){
    case Format::Float:n=miot_beacon_obj_f32(obj,objectId,value.number);break;
    case Format::Int8:n=miot_beacon_obj_u8(obj,objectId,uint8_t(int8_t(value.number)));break;
    case Format::UInt8:n=miot_beacon_obj_u8(obj,objectId,uint8_t(value.number));break;
    case Format::Int16:n=miot_beacon_obj_i16(obj,objectId,int16_t(value.number));break;
    case Format::UInt16:n=miot_beacon_obj_u16(obj,objectId,uint16_t(value.number));break;
    case Format::Int32:n=miot_beacon_obj_u32(obj,objectId,uint32_t(int32_t(value.number)));break;
    case Format::UInt32:n=miot_beacon_obj_u32(obj,objectId,uint32_t(value.number));break;
    default:return -1;
  }
  const size_t overhead=includeMac?18:12;
  if(overhead+n>24)return -3;
  uint32_t counter=0;
  // Reject rollover; a failed encryption still consumes the reservation.
  if(!reserve(context,counter)||counter==UINT32_MAX)return -2;
  // 31 bytes minus flags (3) and FE95 service-data overhead (4).
  // No-MAC is allowed only when the authorized profile specifies it and
  // the radio broadcasts using the actual MAC from identity.
  return includeMac?miot_beacon_frame_v5(&identity,counter,obj,n,out,cap):
    miot_beacon_frame_v5_nomac(&identity,counter,obj,n,out,cap);
}
}
