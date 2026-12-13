#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>

// MIoT-Spec application contract, independent of the radio and the SDK.
// Product-specific instance IDs must come from the authorized product export.
// This file has no product ID, keys, registration implementation or fake auth.
namespace g3miot {
enum class Field : uint8_t { Temperature, Humidity, CO2, PM25, TVOC, Battery, Count };
constexpr size_t count=static_cast<size_t>(Field::Count);
enum class Format : uint8_t { Float, Int8, UInt8, Int16, UInt16, Int32, UInt32 };
struct Snapshot {
  float values[count];
};
inline const char *name(Field field) {
  switch(field){
    case Field::Temperature:return "temperature";
    case Field::Humidity:return "relative-humidity";
    case Field::CO2:return "co2-density";
    case Field::PM25:return "pm2.5-density";
    case Field::TVOC:return "tvoc-density";
    case Field::Battery:return "battery-level";
    default:return "";
  }
}
inline const char *unit(Field field){
  switch(field){
    case Field::Temperature:return "celsius";
    case Field::Humidity: case Field::Battery:return "percentage";
    case Field::CO2:return "ppm";
    case Field::PM25:return "ug/m3";
    case Field::TVOC:return "ppb";
    default:return "";
  }
}
inline bool physical(Field field,float value){
  if(!isfinite(value))return false;
  switch(field){
    case Field::Temperature:return value>=-40&&value<=85;
    case Field::Humidity: case Field::Battery:return value>=0&&value<=100;
    case Field::CO2:case Field::PM25:case Field::TVOC:return value>=0&&value<=65535;
    default:return false;
  }
}
struct Property {
  Field field;
  uint16_t siid,piid;
  Format format;
  float minimum,maximum,step;
  bool notify;
};
struct Profile {
  const Property *properties;
  size_t size;
};
inline bool representable(Format f,float v){
  if(!isfinite(v))return false;
  if(f==Format::Float)return true;
  if(truncf(v)!=v)return false;
  switch(f){
    case Format::Int8:return v>=-128&&v<=127;
    case Format::UInt8:return v>=0&&v<=255;
    case Format::Int16:return v>=-32768&&v<=32767;
    case Format::UInt16:return v>=0&&v<=65535;
    // Use only the exact-integer range of the float sensor source.
    case Format::Int32:return v>=-16777216&&v<=16777216;
    case Format::UInt32:return v>=0&&v<=16777216;
    default:return false;
  }
}
inline bool validProfile(Profile p){
  if(!p.properties||!p.size||p.size>count)return false;
  for(size_t i=0;i<p.size;++i){
    const auto &a=p.properties[i];
    if(static_cast<size_t>(a.field)>=count||!a.siid||!a.piid||
       !representable(a.format,a.minimum)||!representable(a.format,a.maximum)||
       a.maximum<a.minimum||!isfinite(a.step)||a.step<=0||
       !representable(a.format,a.step))return false;
    // Only allow compatible product range granularity.
    const float steps=(a.maximum-a.minimum)/a.step;
    if(!isfinite(steps)||fabsf(steps-roundf(steps))>0.01f)return false;
    for(size_t j=0;j<i;++j){
      const auto &b=p.properties[j];
      if(a.field==b.field||(a.siid==b.siid&&a.piid==b.piid))return false;
    }
  }
  return true;
}
struct Value {
  Format format;
  float number;
};
enum class Result : uint8_t { Ok, NoProfile, Unauthorized, NotFound, Unavailable };
inline Result convert(const Property &p,const Snapshot &s,Value &out){
  const size_t i=static_cast<size_t>(p.field);
  if(i>=count)return Result::NotFound;
  const float v=s.values[i];
  if(!physical(p.field,v)||v<p.minimum||v>p.maximum)return Result::Unavailable;
  const float quantized=p.minimum+roundf((v-p.minimum)/p.step)*p.step;
  if(!representable(p.format,quantized)||quantized<p.minimum||
       quantized>p.maximum+0.0001f)return Result::Unavailable;
  out={p.format,quantized>p.maximum?p.maximum:quantized};
  return Result::Ok;
}
// SDK owns registration, credential storage, session verification and transport.
// The caller presents the result of the SDK's authenticated session check,
// never a phone-provided or WebUI-provided flag.
struct Session { bool registered, authenticated; };
inline Result get(Profile p,const Snapshot &s,Session session,uint16_t siid,
                  uint16_t piid,Value &out){
  if(!session.registered||!session.authenticated)return Result::Unauthorized;
  if(!validProfile(p))return Result::NoProfile;
  for(size_t i=0;i<p.size;++i)
    if(p.properties[i].siid==siid&&p.properties[i].piid==piid)
      return convert(p.properties[i],s,out);
  return Result::NotFound;
}
// Coordinator calls this once on its serialized SDK owner task. Callback must
// enqueue/copy Value before returning. Registration loss drops report history.
// False return (SDK busy/failure) preserves the value for retry with backoff.
class Reporter {
  bool sent_[count]={};
  float previous_[count]={};
  uint32_t sentAt_[count]={};
  uint32_t lastAttempt_=0;
  bool attempted_=false;
  size_t next_=0;
public:
  void reset(){
    for(size_t i=0;i<count;++i)sent_[i]=false;
    attempted_=false;next_=0;
  }
  template<class Send> bool poll(Profile p,const Snapshot &s,bool registered,
                           bool permitted,uint32_t now,Send send){
    if(!registered||!validProfile(p)){reset();return false;}
    if(!permitted||(attempted_&&uint32_t(now-lastAttempt_)<2000))return false;
    for(size_t n=0;n<p.size;++n){
      const size_t j=(next_+n)%p.size;
      const Property &prop=p.properties[j];
      if(!prop.notify)continue;
      Value value{};
      size_t i=static_cast<size_t>(prop.field);
      if(convert(prop,s,value)!=Result::Ok){sent_[i]=false;continue;}
      if(sent_[i]&&previous_[i]==value.number&&uint32_t(now-sentAt_[i])<60000)
        continue;
      attempted_=true;lastAttempt_=now;next_=(j+1)%p.size;
      if(!send(prop.siid,prop.piid,value))return false;
      sent_[i]=true;previous_[i]=value.number;sentAt_[i]=now;
      return true;
    }
    return false;
  }
};
// Integration boundary for an authorized SDK port. Registration and the
// authorization of each inbound request are determined by that SDK. The port
// supplies a copy of the owner-task sample; no SDK callback reads G3's mutable
// ArduinoJson or sensor objects. No radio ownership is assumed here.
class Application {
  Profile profile_;
  Reporter reporter_;
public:
  explicit Application(Profile profile):profile_(profile){}
  Result read(const Snapshot &sample,Session verifiedSession,uint16_t siid,
              uint16_t piid,Value &out) const{
    return get(profile_,sample,verifiedSession,siid,piid,out);
  }
  template<class Send> bool report(const Snapshot &sample,bool registered,
                                  bool resourcesPermitted,uint32_t now,Send send){
    return reporter_.poll(profile_,sample,registered,resourcesPermitted,now,send);
  }
  void registrationLost(){reporter_.reset();}
};

}
