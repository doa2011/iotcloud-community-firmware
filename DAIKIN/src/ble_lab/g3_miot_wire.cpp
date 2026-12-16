#include "../../include/g3_miot_wire.h"
#include "miot_ble/miot_spec.h"
#include "miot_ble/miot_crypto.h"
#include <string.h>

namespace g3miot {
namespace {
constexpr size_t maxGet=12, maxPlain=6+maxGet*11;
static_assert(maxGet<=MIOT_SPEC_MAX_ARGS,"upstream GET capacity");
uint16_t le16(const uint8_t *p){return uint16_t(p[0])|(uint16_t(p[1])<<8);}
void put16(uint8_t *p,uint16_t v){p[0]=uint8_t(v);p[1]=uint8_t(v>>8);}
bool valueToSdk(uint16_t siid,uint16_t piid,Value v,miot_spec_value_t &out){
  if(!siid||siid>255||!piid||!representable(v.format,v.number))return false;
  out={};out.siid=uint8_t(siid);out.piid=piid;
  switch(v.format){
    case Format::Float:out.type=MIOT_TYPE_FLOAT;out.val.f=v.number;break;
    case Format::Int8:out.type=MIOT_TYPE_I8;out.val.u8=uint8_t(int8_t(v.number));break;
    case Format::UInt8:out.type=MIOT_TYPE_U8;out.val.u8=uint8_t(v.number);break;
    case Format::Int16:out.type=MIOT_TYPE_I16;out.val.u16=uint16_t(int16_t(v.number));break;
    case Format::UInt16:out.type=MIOT_TYPE_U16;out.val.u16=uint16_t(v.number);break;
    case Format::Int32:out.type=MIOT_TYPE_I32;out.val.i32=int32_t(v.number);break;
    case Format::UInt32:out.type=MIOT_TYPE_U32;out.val.u32=uint32_t(v.number);break;
    default:return false;
  }
  return true;
}
}
bool WireSession::open(uint32_t conn,const uint8_t *keys,size_t len){
  if(active_||!keys||len!=sizeof(keys_)||!runtime_.sessionAuthorized(conn))return false;
  uint8_t bits=0;for(size_t i=0;i<len;++i)bits|=keys[i];
  if(!bits)return false;
  memcpy(keys_,keys,len);connection_=conn;epoch_=runtime_.registrationEpoch();
  active_=true;tx_=0;received_=false;lastRx_=0;
  return true;
}
void WireSession::reset(){
  volatile uint8_t *p=keys_;
  for(size_t i=0;i<sizeof(keys_);++i)p[i]=0;
  active_=received_=false;tx_=lastRx_=connection_=0;
}
bool WireSession::permitted(){
  if(active_&&(!runtime_.sessionAuthorized(connection_)||epoch_!=runtime_.registrationEpoch()))reset();
  return active_;
}
int WireSession::seal(const uint8_t *plain,size_t len,uint8_t *out,size_t cap){
  if(!permitted()||!out||cap<len+6||tx_>65535)return -1;
  const auto seq=uint16_t(tx_++);
  put16(out,seq);
  if(miot_spec_frame_encrypt(keys_,keys_+32,seq,plain,len,out+2)!=0)return -2;
  return int(len+6);
}
int WireSession::receive(uint32_t conn,const uint8_t *in,size_t len,uint8_t *out,size_t cap){
  if(!permitted()||conn!=connection_||!in||!out||len<11||len>6+6+maxGet*3)return -1;
  const auto seq=le16(in);
  if(received_&&seq<=lastRx_)return -2;
  uint8_t request[6+maxGet*3];
  const size_t n=len-6;
  if(miot_spec_frame_decrypt(keys_+16,keys_+36,seq,in+2,n,request)!=0)return -3;
  // Consume authenticated sequence numbers even for malformed requests.
  received_=true;lastRx_=seq;
  const auto header=le16(request);
  if((header>>12)!=MIOT_SPEC_VER||(header&0x0fff)!=n)return -4;
  const auto tid=le16(request+2);
  uint8_t reply[maxPlain];
  if(request[4]==MIOT_OP_VERSION_XCH&&n==5){
    int m=miot_spec_build_version_reply(tid,reply,sizeof(reply));
    return m>0?seal(reply,size_t(m),out,cap):-4;
  }
  if(request[4]!=MIOT_OP_GET||n<6)return -4;
  const size_t count=request[5];
  if(!count||count>maxGet||n!=6+3*count)return -4;
  // Reuse upstream GET reply codec one property at a time. Avoid allocating
  // the vendor's twelve large string-capable argument structures on ESP32.
  size_t used=6;
  reply[4]=MIOT_OP_GET_REPLY;reply[5]=uint8_t(count);
  put16(reply+2,tid);
  for(size_t i=0;i<count;++i){
    const uint8_t *q=request+6+i*3;
    const uint8_t siid=q[0];const uint16_t piid=le16(q+1);
    Value value{};miot_spec_value_t item{};
    if(runtime_.read(conn,siid,piid,value)!=Result::Ok||!valueToSdk(siid,piid,value,item)){
      item={};item.siid=siid;item.piid=piid;item.result=1;
    }
    uint8_t one[32];
    const int bytes=miot_spec_build_get_reply(tid,&item,1,one,sizeof(one));
    if(bytes<6||used+size_t(bytes-6)>sizeof(reply))return -4;
    memcpy(reply+used,one+6,size_t(bytes-6));used+=size_t(bytes-6);
  }
  put16(reply,uint16_t((MIOT_SPEC_VER<<12)|used));
  return seal(reply,used,out,cap);
}
int WireSession::report(uint16_t tid,uint16_t siid,uint16_t piid,Value value,uint8_t *out,size_t cap){
  if(!permitted())return -1;
  Value current{};
  if(runtime_.read(connection_,siid,piid,current)!=Result::Ok||
     current.format!=value.format||current.number!=value.number)return -1;
  miot_spec_value_t item{};
  if(!valueToSdk(siid,piid,current,item))return -1;
  uint8_t plain[32];
  const int n=miot_spec_build_props_changed(tid,&item,1,plain,sizeof(plain));
  return n>0?seal(plain,size_t(n),out,cap):-4;
}
}
