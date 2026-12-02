#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>

// Real task runtime counters where the installed core supplies them. Never
// substitute loop duration, clock frequency or heap use for system CPU load.
class DeviceTelemetry {
 public:
  void poll(){
    if(uint32_t(millis()-at_)<2000)return;
    at_=millis();
#if configUSE_TRACE_FACILITY && configGENERATE_RUN_TIME_STATS
    const UBaseType_t capacity=uxTaskGetNumberOfTasks()+8;
    auto *tasks=(TaskStatus_t*)malloc(sizeof(TaskStatus_t)*capacity);
    if(!tasks){cpu_=NAN;return;}
    configRUN_TIME_COUNTER_TYPE total=0;
    const UBaseType_t count=uxTaskGetSystemState(tasks,capacity,&total);
    uint32_t idle=0;
    for(UBaseType_t i=0;i<count;++i)
      if(!strncmp(tasks[i].pcTaskName,"IDLE",4))idle+=(uint32_t)tasks[i].ulRunTimeCounter;
    free(tasks);
    const uint32_t elapsed=(uint32_t)total-total_;
    if(count&&sampled_&&elapsed)cpu_=constrain(100.0f*(1.0f-float(idle-idle_)/(double(elapsed)*portNUM_PROCESSORS)),0.0f,100.0f);
    else cpu_=NAN;
    total_=(uint32_t)total;idle_=idle;sampled_=count!=0;
#endif
  }
  float cpuPercent()const{return cpu_;}
 private:
  float cpu_=NAN;
  uint32_t at_=0,total_=0,idle_=0;
  bool sampled_=false;
};
