#include "g3_miot_wire.h"
#include "g3_miot_beacon.h"
#include "miot_ble/miot_crypto.h"
#include "miot_ble/miot_spec.h"
#include <openssl/evp.h>
#include <cassert>
#include <cstring>
using namespace g3miot;
static int aes(void *,int enc,const uint8_t key[16],const uint8_t nonce[12],
    const uint8_t *aad,size_t aadLen,const uint8_t *in,size_t len,uint8_t *out,uint8_t tag[4]){
  EVP_CIPHER_CTX *ctx=EVP_CIPHER_CTX_new();if(!ctx)return -1;
  int n=0;
  int ok=EVP_CipherInit_ex(ctx,EVP_aes_128_ccm(),nullptr,nullptr,nullptr,enc)
      &&EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_CCM_SET_IVLEN,12,nullptr)
      &&EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_CCM_SET_TAG,4,enc?nullptr:tag)
      &&EVP_CipherInit_ex(ctx,nullptr,nullptr,key,nonce,enc)
      &&EVP_CipherUpdate(ctx,nullptr,&n,nullptr,int(len));
  if(ok&&aadLen)ok=EVP_CipherUpdate(ctx,nullptr,&n,aad,int(aadLen));
  if(ok)ok=EVP_CipherUpdate(ctx,out,&n,in,int(len));
  if(ok&&enc)ok=EVP_CipherFinal_ex(ctx,out+n,&n)&&EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_CCM_GET_TAG,4,tag);
  EVP_CIPHER_CTX_free(ctx);return ok?0:-1;
}
struct TestPort final:Port{
  bool verified=false,live=false;
  bool start(Runtime &) override {live=true;return true;}
  bool stop() override {live=false;return true;}
  bool poll() override {return true;}
  bool registrationWindow(bool) override {return true;}
  bool registered()const override{return true;}
  bool authenticated(uint32_t c)const override{return live&&verified&&c==7;}
  bool advertising()const override{return false;}
  bool submit(uint16_t,uint16_t,Value)override{return true;}
};
int main(){
  miot_crypto_ops_t crypto{};crypto.aes_ccm=aes;miot_crypto_set_ops(&crypto);
  // Non-product values and ephemeral local test keys, never in firmware.
  const Property p[]={{Field::Temperature,101,11,Format::Float,-40,85,0.5f,true},
    {Field::CO2,101,12,Format::UInt16,0,65535,1,true}};
  const Snapshot sample{{23.3f,NAN,512,NAN,NAN,NAN}};
  TestPort port;Runtime runtime(port,{p,2});WireSession wire(runtime);
  uint8_t keys[40];for(unsigned i=0;i<sizeof(keys);++i)keys[i]=uint8_t(i+1);
  assert(!wire.open(7,keys,sizeof(keys)));
  runtime.tick(100,sample,100,true,false);
  assert(!wire.open(7,keys,sizeof(keys)));
  port.verified=true;assert(wire.open(7,keys,sizeof(keys)));
  assert(!wire.open(7,keys,sizeof(keys)));
  uint8_t req[]={15,0x20,0x55,0,MIOT_OP_GET,3,101,11,0,101,12,0,101,13,0};
  uint8_t frame[64]={},reply[160]={},data[160]={};
  auto send=[&](uint16_t seq){
    frame[0]=uint8_t(seq);frame[1]=uint8_t(seq>>8);
    assert(miot_spec_frame_encrypt(keys+16,keys+36,seq,req,sizeof(req),frame+2)==0);
  };
  send(1);assert(wire.receive(8,frame,sizeof(req)+6,reply,sizeof(reply))<0);
  frame[sizeof(req)+5]^=1;assert(wire.receive(7,frame,sizeof(req)+6,reply,sizeof(reply))<0);
  send(1);
  int n=wire.receive(7,frame,sizeof(req)+6,reply,sizeof(reply));assert(n>6);
  assert(miot_spec_frame_decrypt(keys,keys+32,0,reply+2,size_t(n-6),data)==0);
  assert(data[4]==MIOT_OP_GET_REPLY&&data[5]==3&&data[2]==0x55);
  assert(data[6]==101&&data[7]==11&&data[9]==0&&data[11]==4&&data[12]==0x90);
  float t;memcpy(&t,data+13,4);assert(t==23.5f);
  assert(data[17]==101&&data[18]==12&&data[24]==0&&data[25]==2);
  assert(data[26]==101&&data[27]==13&&data[29]==1);
  assert(wire.receive(7,frame,sizeof(req)+6,reply,sizeof(reply))<0);
  send(2);req[4]=MIOT_OP_SET;send(2);
  assert(wire.receive(7,frame,sizeof(req)+6,reply,sizeof(reply))<0);
  req[4]=MIOT_OP_GET;req[0]=14;send(3);
  assert(wire.receive(7,frame,sizeof(req)+6,reply,sizeof(reply))<0);
  assert(wire.report(0,101,11,{Format::Float,100},reply,sizeof(reply))<0);
  n=wire.report(1,101,11,{Format::Float,23.5f},reply,sizeof(reply));assert(n>6);
  assert(miot_spec_frame_decrypt(keys,keys+32,1,reply+2,size_t(n-6),data)==0);
  assert(data[4]==MIOT_OP_PROP_CHANGED&&data[5]==1);
  miot_beacon_cfg_t identity{};identity.pid=0x1234;
  identity.mac_air[0]=0x10;identity.mac_air[5]=0x20;
  memcpy(identity.beacon_key,keys,16);
  uint32_t counter=0x10203040;
  auto reserve=[](void *ctx,uint32_t &v)->bool{auto &next=*static_cast<uint32_t *>(ctx);if(next==UINT32_MAX)return false;v=next++;return true;};
  uint8_t adv[24]={},nonce[12]={},sealed[16]={},object[8]={};
  assert(encodeBeacon(runtime,identity,0x4242,{Format::Float,23.5f},true,reserve,&counter,adv,sizeof(adv))<0);
  assert(counter==0x10203040);
  n=encodeBeacon(runtime,identity,0x4242,{Format::UInt16,512},true,reserve,&counter,adv,sizeof(adv));
  assert(n==23);
  memcpy(nonce,identity.mac_air,6);nonce[6]=0x34;nonce[7]=0x12;
  nonce[8]=0x40;nonce[9]=0x30;nonce[10]=0x20;nonce[11]=0x10;
  memcpy(sealed,adv+11,5);memcpy(sealed+5,adv+n-4,4);
  const uint8_t aad=0x11;
  assert(miot_ccm_decrypt(identity.beacon_key,nonce,&aad,1,sealed,5,object)==0);
  assert(object[0]==0x42&&object[1]==0x42&&object[2]==2&&object[3]==0&&object[4]==2);
  n=encodeBeacon(runtime,identity,0x4243,{Format::Float,23.5f},false,reserve,&counter,adv,sizeof(adv));
  assert(n==19&&!(adv[0]&0x10));
  nonce[8]=0x41;memcpy(sealed,adv+5,7);memcpy(sealed+7,adv+n-4,4);
  assert(miot_ccm_decrypt(identity.beacon_key,nonce,&aad,1,sealed,7,object)==0);
  assert(object[0]==0x43&&object[1]==0x42&&object[2]==4);
  memcpy(&t,object+3,4);assert(t==23.5f);
  counter=UINT32_MAX;
  assert(encodeBeacon(runtime,identity,0x4242,{Format::UInt16,512},true,reserve,&counter,adv,sizeof(adv))<0);
  runtime.registrationLost();
  assert(wire.report(1,101,11,{Format::Float,23.5f},reply,sizeof(reply))<0);
  runtime.tick(101,sample,101,false,false);
  assert(encodeBeacon(runtime,identity,0x4242,{Format::UInt16,512},true,reserve,&counter,adv,sizeof(adv))<0);
  assert(wire.report(1,101,11,{Format::Float,23.5f},reply,sizeof(reply))<0);
  assert(wire.receive(7,frame,sizeof(req)+6,reply,sizeof(reply))<0);
}
