#include "GpsConfigurator.h"
#include <cstring>
namespace {
uint16_t u16(const uint8_t *p){return p[0]|uint16_t(p[1])<<8;}
void put16(uint8_t *p,uint16_t v){p[0]=v;p[1]=v>>8;}
void put32(uint8_t *p,uint32_t v){for(int i=0;i<4;++i)p[i]=v>>(8*i);}
bool enabledGnss(const uint8_t *p,size_t n,uint8_t gnss){
  for(size_t i=4;i+8<=n;i+=8)if(p[i]==gnss)return p[i+4]&1;
  return false;
}
}
bool GpsConfigurator::send(uint8_t cls,uint8_t id,const uint8_t *data,uint16_t length){
  if(!send_||length>sizeof(expected_))return false;
  uint8_t frame[104]={0xB5,0x62,cls,id,uint8_t(length),uint8_t(length>>8)};
  if(length)memcpy(frame+6,data,length);
  uint8_t a=0,b=0;for(size_t i=2;i<size_t(6+length);++i){a+=frame[i];b+=a;}
  frame[6+length]=a;frame[7+length]=b;return send_(frame,length+8,context_);
}
void GpsConfigurator::finish(bool success,const char *text){
  success_=success;recover_=!success&&baudSent_;result_=true;state_=State::Idle;queued_=false;
  snprintf(status_,sizeof(status_),"%s",text);
}
void GpsConfigurator::query(uint8_t id,State state,uint32_t now){
  id_=id;state_=state;at_=now;queued_=false;const uint8_t port=1;
  if(!send(6,id,id==0?&port:nullptr,id==0?1:0))finish(false,"GPS command write failed");
}
bool GpsConfigurator::start(Operation operation,uint32_t value,uint32_t now,bool txEnabled,uint32_t linkBaud){
  if(busy())return false;
  result_=false;recover_=baudSent_=false;
  if(!txEnabled||!send_){snprintf(status_,sizeof(status_),"Enable command link; connect ESP TX to GPS RX");return false;}
  if(operation!=Operation::Probe&&!identified_){snprintf(status_,sizeof(status_),"Probe receiver first (UBX required)");return false;}
  if(operation==Operation::Rate&&(!(value==1||value==2||value==5||value==10)||
     (value>1&&linkBaud<38400)||(value>=10&&linkBaud<115200))){
    snprintf(status_,sizeof(status_),"Use 38400+ baud for 2/5 Hz; 115200 for 10 Hz");return false;
  }
  if((operation==Operation::Constellations&&value>2)||(operation==Operation::Power&&value>1))return false;
  operation_=operation;value_=value;expectedLength_=0;
  snprintf(status_,sizeof(status_),"Reading receiver settings...");
  if(operation==Operation::Probe){state_=State::Query;id_=4;at_=now;
    if(!send(0x0A,4,nullptr,0))finish(false,"Probe write failed");
  }else query(operation==Operation::Rate?8:operation==Operation::Baud?0:
      operation==Operation::Constellations||(operation==Operation::Power&&value)?0x3E:0x11,State::Query,now);
  return busy();
}
void GpsConfigurator::packet(uint8_t cls,uint8_t id,const uint8_t *data,uint16_t length){
  if(!busy()||queued_)return;
  const bool ack=cls==5&&(id==0||id==1)&&length==2&&data[0]==6&&data[1]==id_;
  const bool reply=cls==(operation_==Operation::Probe?0x0A:6)&&id==id_;
  if(!ack&&!reply)return;
  if(ack&&id==1&&state_!=State::Ack)return;
  responseClass_=cls;responseId_=id;responseLength_=length>sizeof(response_)?sizeof(response_):length;
  memcpy(response_,data,responseLength_);queued_=true;
}
void GpsConfigurator::queried(uint32_t now){
  if(operation_==Operation::Probe){
    if(responseLength_<40){finish(false,"Invalid receiver identity reply");return;}
    memcpy(model_,response_,30);model_[30]=0;
    for(char *p=model_;*p;++p)if((uint8_t)*p<32||(uint8_t)*p>126)*p=' ';
    identified_=true;finish(true,"UBX receiver detected; settings can be queried");return;
  }
  if(operation_==Operation::Power&&id_==0x3E){
    if(responseLength_<4||response_[0]!=0||responseLength_!=4+8*response_[3]){finish(false,"Invalid GNSS settings reply");return;}
    if(enabledGnss(response_,responseLength_,6)){finish(false,"Select GPS-only before receiver power save");return;}
    query(0x11,State::Query,now);return;
  }
  if(responseLength_>sizeof(expected_)){finish(false,"Unsupported configuration payload size");return;}
  memcpy(expected_,response_,responseLength_);expectedLength_=responseLength_;
  if(operation_==Operation::Rate){
    if(expectedLength_!=6){finish(false,"Unsupported update-rate reply");return;}
    put16(expected_,1000/value_);put16(expected_+2,1);
  }else if(operation_==Operation::Baud){
    if(expectedLength_!=20||expected_[0]!=1){finish(false,"Receiver UART1 settings unavailable");return;}
    const uint32_t allowed[]={4800,9600,19200,38400,57600,115200};bool valid=false;
    for(auto rate:allowed)if(value_==rate)valid=true;
    if(!valid){finish(false,"Unsupported UART baud");return;}
    put32(expected_+8,value_);
  }else if(operation_==Operation::Power){
    if(expectedLength_!=2){finish(false,"Receiver power mode unsupported");return;}
    expected_[1]=value_?1:0;
  }else{
    if(expectedLength_<4||expected_[0]!=0||expectedLength_!=4+8*expected_[3]){finish(false,"Unsupported GNSS settings format");return;}
    bool gps=false,target=value_==0;
    for(uint16_t i=4;i+8<=expectedLength_;i+=8){
      const uint8_t gnss=expected_[i];if(gnss!=0&&gnss!=2&&gnss!=3&&gnss!=4&&gnss!=6)continue;
      const bool enable=gnss==0||(value_==1&&gnss==6)||(value_==2&&gnss==2);
      if(enable&&expected_[i+2]<4){finish(false,"Requested constellation lacks tracking channels");return;}
      if(gnss==0)gps=true;if((value_==1&&gnss==6)||(value_==2&&gnss==2))target=true;
      expected_[i+4]=(expected_[i+4]&~1U)|(enable?1:0);
    }
    if(!gps||!target){finish(false,"Requested constellation not advertised by receiver");return;}
  }
  queued_=false;at_=now;
  state_=operation_==Operation::Baud?State::BaudWait:State::Ack;
  if(!send(6,id_,expected_,expectedLength_)){finish(false,"GPS command write failed");return;}
  baudSent_=operation_==Operation::Baud;
  snprintf(status_,sizeof(status_),"Applying; waiting for receiver verification...");
}
void GpsConfigurator::tick(uint32_t now){
  if(!busy())return;
  if(queued_){
    queued_=false;
    if(responseClass_==5&&responseId_==0){finish(false,"Receiver rejected this setting (NAK)");return;}
    if(state_==State::Query)queried(now);
    else if(state_==State::Ack&&responseClass_==5)query(id_,State::Verify,now);
    else if(state_==State::Verify&&responseClass_==6){
      bool same=responseLength_==expectedLength_&&!memcmp(response_,expected_,expectedLength_);
      if(operation_==Operation::Power&&value_==0&&responseLength_==2&&response_[1]==4)same=true;
      finish(same,same?"Receiver setting verified (RAM; not saved to GPS flash)":"Readback differs; setting not verified");return;
    }
  }
  if(state_==State::BaudWait&&uint32_t(now-at_)>=120){
    if(!change_){finish(false,"UART baud switch unavailable");return;}
    change_(value_,context_);query(0,State::Verify,now);
  }else if(busy()&&uint32_t(now-at_)>=2500)finish(false,"No receiver reply; check wiring / UBX support");
}
