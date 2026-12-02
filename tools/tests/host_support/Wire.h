#pragma once

// Register-level host magnetometers, for execution of the real compass driver.
#include <array>
#include <cstdint>
#include <map>
#include <vector>

namespace HostWire {
struct Device { std::array<uint8_t,256> registers{}; bool hmc = false, wideRegister=false; };
inline std::map<uint8_t,Device> devices;
inline void reset() { devices.clear(); }
inline void addHmc() {
  Device d; d.hmc=true; d.registers[0x0A]='H'; d.registers[0x0B]='4'; d.registers[0x0C]='3';
  devices[0x1E]=d;
}
inline void addQmc() { Device d; d.registers[0x0D]=0xFF; devices[0x0D]=d; }
inline void setHmc(int16_t x,int16_t y,int16_t z,uint8_t status=1) {
  auto &r=devices.at(0x1E).registers;
  const int16_t axes[]={x,z,y};
  for(int i=0;i<3;++i){r[3+i*2]=uint16_t(axes[i])>>8;r[4+i*2]=uint16_t(axes[i])&255;}
  r[9]=status;
}
inline void setQmc(int16_t x,int16_t y,int16_t z,uint8_t status=1) {
  auto &r=devices.at(0x0D).registers;
  const int16_t axes[]={x,y,z};
  for(int i=0;i<3;++i){r[i*2]=uint16_t(axes[i])&255;r[1+i*2]=uint16_t(axes[i])>>8;}
  r[6]=status;
}
} // namespace HostWire

class TwoWire {
 public:
  explicit TwoWire(int) {}
  bool begin(int sda,int scl,uint32_t=0) { return sda>=0&&scl>=0&&sda!=scl; }
  void setTimeOut(uint16_t) {}
  void beginTransmission(uint8_t address) { address_=address; written_.clear(); }
  size_t write(uint8_t value) { written_.push_back(value); return 1; }
  uint8_t endTransmission(bool=true) {
    auto d=HostWire::devices.find(address_);
    if(d==HostWire::devices.end())return 4;
    if(written_.empty())return 0;
    if(d->second.wideRegister){
      if(written_.size()!=2||written_[0]!=0)return 4;
      reg_=written_[1];return 0;
    }
    reg_=written_[0];
    for(size_t i=1;i<written_.size();++i)d->second.registers[uint8_t(reg_+i-1)]=written_[i];
    return 0;
  }
  size_t requestFrom(uint8_t address,size_t count) {
    queue_.clear();position_=0;
    auto d=HostWire::devices.find(address);
    if(d==HostWire::devices.end())return 0;
    for(size_t i=0;i<count;++i)queue_.push_back(d->second.registers[uint8_t(reg_+i)]);
    if(count==6&&reg_==(d->second.hmc?3:0))d->second.registers[d->second.hmc?9:6]&=uint8_t(~1);
    return queue_.size();
  }
  int read() { return position_<queue_.size()?queue_[position_++]:-1; }
 private:
  uint8_t address_=0,reg_=0;
  std::vector<uint8_t> written_,queue_;
  size_t position_=0;
};
