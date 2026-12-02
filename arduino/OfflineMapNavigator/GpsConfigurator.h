#pragma once
#include <Arduino.h>

// u-blox 8/M8 legacy UBX configuration. No automatic flash saves or resets.
// Receive hooks only queue replies; writes and UART changes run in tick/start.
class GpsConfigurator {
 public:
  enum class Operation:uint8_t {Probe,Rate,Baud,Constellations,Power};
  using Send=bool (*)(const uint8_t*,size_t,void*);
  using BaudChange=void (*)(uint32_t,void*);
  void attach(Send send,BaudChange change,void *context){send_=send;change_=change;context_=context;}
  void reset(){state_=State::Idle;identified_=false;queued_=result_=false;snprintf(status_,sizeof(status_),"Receiver not probed");}
  bool start(Operation operation,uint32_t value,uint32_t now,bool txEnabled,uint32_t linkBaud);
  void packet(uint8_t cls,uint8_t id,const uint8_t *data,uint16_t length);
  void tick(uint32_t now);
  bool busy()const{return state_!=State::Idle;}
  bool identified()const{return identified_;}
  const char *status()const{return status_;}
  const char *model()const{return model_;}
  bool takeResult(bool &success,bool &recoverBaud){if(!result_)return false;result_=false;success=success_;recoverBaud=recover_;return true;}
  Operation operation()const{return operation_;}
  uint32_t requested()const{return value_;}
 private:
  enum class State:uint8_t {Idle,Query,Ack,Verify,BaudWait};
  State state_=State::Idle;
  Operation operation_=Operation::Probe;
  Send send_=nullptr;BaudChange change_=nullptr;void *context_=nullptr;
  uint8_t id_=0,responseClass_=0,responseId_=0,expected_[96]{},response_[128]{};
  uint16_t expectedLength_=0,responseLength_=0;
  uint32_t value_=0,at_=0;
  bool queued_=false,result_=false,success_=false,recover_=false,identified_=false,baudSent_=false;
  char status_[80]="Receiver not probed",model_[41]{};
  bool send(uint8_t cls,uint8_t id,const uint8_t *data,uint16_t length);
  void query(uint8_t id,State state,uint32_t now);
  void finish(bool success,const char *text);
  void queried(uint32_t now);
};
