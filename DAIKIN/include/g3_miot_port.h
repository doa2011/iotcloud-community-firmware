#pragma once
#include "g3_miot.h"

// Authorized vendor glue implements this API; no credentials, advertising,
// or authentication are supplied by G3. All methods (including read callback)
// execute on one serialized owner. Vendor radio callbacks must marshal there.
namespace g3miot {
enum class Life : uint8_t { Off, Starting, Running, Stopping, Failed };
class Runtime;
class Port {
public:
  virtual ~Port() {}
  // Start with registration closed. Restore only the SDK's own credentials.
  // Even on failure, stop() must be safe to call for partial cleanup.
  virtual bool start(Runtime &application)=0;
  // True only when controller, host, callbacks and owned buffers are stopped.
  // Must not erase a legitimate registration during an ordinary stop.
  virtual bool stop()=0;
  virtual bool poll()=0;
  virtual bool registrationWindow(bool open)=0;
  virtual bool registered() const=0;
  virtual bool authenticated(uint32_t connection) const=0;
  virtual bool advertising() const=0;
  // True means SDK accepted/copied this property (not cloud delivery).
  virtual bool submit(uint16_t siid,uint16_t piid,Value value)=0;
};
struct Status {
  Life life=Life::Off;
  bool settled=true,registered=false,known=false,window=false,advertising=false;
  uint32_t reports=0;
  int error=0;
};

// Entire runtime is owned by one SDK worker. No radio action is performed
// from the UART / web command task. A copy of the latest valid sensor snapshot
// and resource decision enter at tick(). The SDK calls read() on its owner.
class Runtime {
  Port &port_;
  Application app_;
  bool configured_,allowed_=false,started_=false;
  Snapshot sample_{{NAN,NAN,NAN,NAN,NAN,NAN}};
  uint32_t writtenAt_=0,now_=0,windowAt_=0,registrationEpoch_=0;
  Status status_;
  bool fresh()const{return uint32_t(now_-writtenAt_)<=3000;}
  void closeWindow(){
    if(status_.window){
      if(!port_.registrationWindow(false))status_.error=4;
      status_.window=false;
    }
  }
  void clearSession(){
    status_.known=false;status_.registered=false;status_.advertising=false;
    registrationLost();
  }
  void shutdown(bool failed){
    allowed_=false;
    status_.life=Life::Stopping;
    closeWindow();
    clearSession();
    status_.settled=port_.stop();
    started_=!status_.settled;
    if(!status_.settled)status_.error=5;
    status_.life=(failed||status_.error||!status_.settled)?Life::Failed:Life::Off;
  }
public:
  Runtime(Port &port,Profile profile):port_(port),app_(profile),configured_(validProfile(profile)){}
  const Status &status()const{return status_;}
  bool configured()const{return configured_;}
  bool registrationAuthorized()const{
    return status_.life==Life::Running&&allowed_&&started_&&fresh()&&port_.registered();
  }
  Result localRead(uint16_t siid,uint16_t piid,Value &out)const{
    if(!registrationAuthorized())return Result::Unavailable;
    return app_.read(sample_,{true,true},siid,piid,out);
  }
  bool sessionAuthorized(uint32_t connection)const{
    return registrationAuthorized()&&port_.authenticated(connection);
  }
  Result read(uint32_t connection,uint16_t siid,uint16_t piid,Value &out)const{
    if(status_.life!=Life::Running||!allowed_||!started_||
       !port_.registered()||!port_.authenticated(connection))
      return Result::Unauthorized;
    if(!fresh())return Result::Unavailable;
    return app_.read(sample_,{true,true},siid,piid,out);
  }
  // Called from the authorized SDK owner on unbind, including a rapid
  // unbind/rebind between polls. Never invoked by an unauthenticated peer.
  uint32_t registrationEpoch()const{return registrationEpoch_;}
  void registrationLost(){++registrationEpoch_;app_.registrationLost();}
  // Pairing is a one-shot local request. Never reopen on memory recovery.
  // If busy, reject the request and stop; the owner must ask again.
  void tick(uint32_t now,const Snapshot &snapshot,uint32_t capturedAt,
            bool allow,bool pair){
    now_=now;sample_=snapshot;writtenAt_=capturedAt;
    if(status_.life==Life::Failed){allowed_=false;return;}
    allowed_=allow&&configured_&&fresh();
    if(!allowed_){
      if(started_)shutdown(false);
      return;
    }
    if(!started_){
      status_.life=Life::Starting;status_.settled=false;
      if(!port_.start(*this)){status_.error=1;shutdown(true);return;}
      started_=true;status_.life=Life::Running;
    }
    // Pairing remains closed until an explicit local request, and only for
    // unregistered devices. Closing never unregisters a bound product.
    const bool wasRegistered=status_.registered;
    status_.registered=port_.registered();status_.known=true;
    if(wasRegistered&&!status_.registered)registrationLost();
    if(status_.registered||(status_.window&&uint32_t(now-windowAt_)>=120000))
      closeWindow();
    if(status_.error){shutdown(true);return;}
    if(pair&&!status_.window&&!status_.registered){
      if(!port_.registrationWindow(true)){status_.error=2;shutdown(true);return;}
      status_.window=true;windowAt_=now;
    }
    const bool previouslyRegistered=status_.registered;
    if(!port_.poll()){status_.error=3;shutdown(true);return;}
    status_.registered=port_.registered();
    if(previouslyRegistered&&!status_.registered)registrationLost();
    if(status_.registered)closeWindow();
    if(status_.error){shutdown(true);return;}
    status_.advertising=port_.advertising();
    if(app_.report(sample_,status_.registered,true,now,
        [this](uint16_t siid,uint16_t piid,Value value){
          return port_.registered()&&port_.submit(siid,piid,value);
        }))++status_.reports;
  }
  void suspend(){
    allowed_=false;
    if(started_)shutdown(status_.life==Life::Failed);
  }
};

// Supplied only by the user's private, authorized NimBLE-compatible SDK glue.
Port *authorizedPort();
}
