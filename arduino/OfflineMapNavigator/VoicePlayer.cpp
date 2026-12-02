#include "VoicePlayer.h"
#include "BackgroundService.h"
#include "config.h"
#include <algorithm>
#include <cstring>
#if defined(ARDUINO_ARCH_ESP32)
#include <driver/i2s_std.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif
namespace {
uint32_t wav32(const uint8_t *p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;}
uint16_t wav16(const uint8_t *p){return uint16_t(p[0])|uint16_t(p[1])<<8;}
}
bool VoicePlayer::inspect(File &f,Wave &wave){
  wave={};uint8_t h[16];if(f.size()<44||f.size()>256*1024||!f.seek(0)||f.read(h,12)!=12||memcmp(h,"RIFF",4)||memcmp(h+8,"WAVE",4)||uint64_t(wav32(h+4))+8!=f.size())return false;
  bool fmt=false;while(f.available()){
    if(f.read(h,8)!=8)return false;const uint32_t bytes=wav32(h+4),offset=(uint32_t)f.position();
    const uint64_t end=uint64_t(offset)+bytes+(bytes&1);if(end>f.size())return false;
    if(!memcmp(h,"fmt ",4)){
      if(fmt||bytes<16||f.read(h,16)!=16||wav16(h)!=1||wav16(h+2)!=1||wav32(h+4)!=16000||wav32(h+8)!=32000||wav16(h+12)!=2||wav16(h+14)!=16)return false;
      fmt=true;
    }else if(!memcmp(h,"data",4)){
      if(!fmt||wave.bytes||!bytes||bytes>192000||(bytes&1))return false;wave={offset,bytes};
    }
    if(!f.seek((uint32_t)end))return false;
  }return fmt&&wave.bytes;
}
bool VoicePlayer::initialize(TwoWire &bus){
#if defined(ARDUINO_ARCH_ESP32) && CONFIG_BOARD_PROFILE == 1
  if(initialized_)return true;
  pinMode(CONFIG_AUDIO_AMP_PIN,OUTPUT);digitalWrite(CONFIG_AUDIO_AMP_PIN,HIGH);
  bus.beginTransmission(0x18);if(bus.endTransmission()!=0){snprintf(error_,sizeof(error_),"ES8311 audio codec not found at 0x18");return false;}
  i2s_chan_handle_t channel=nullptr;
  i2s_chan_config_t config=I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO,I2S_ROLE_MASTER);
  config.dma_desc_num=6;config.dma_frame_num=256;config.auto_clear=true;
  if(i2s_new_channel(&config,&channel,nullptr)!=ESP_OK){snprintf(error_,sizeof(error_),"Cannot allocate audio DMA");return false;}
  i2s_std_config_t standard={};
  standard.clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG(16000);standard.clk_cfg.mclk_multiple=I2S_MCLK_MULTIPLE_256;
  standard.slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_STEREO);
  standard.gpio_cfg.mclk=(gpio_num_t)CONFIG_AUDIO_MCLK;standard.gpio_cfg.bclk=(gpio_num_t)CONFIG_AUDIO_BCLK;
  standard.gpio_cfg.ws=(gpio_num_t)CONFIG_AUDIO_WS;standard.gpio_cfg.dout=(gpio_num_t)CONFIG_AUDIO_DOUT;standard.gpio_cfg.din=I2S_GPIO_UNUSED;
  if(i2s_channel_init_std_mode(channel,&standard)!=ESP_OK||i2s_channel_enable(channel)!=ESP_OK){
    i2s_del_channel(channel);snprintf(error_,sizeof(error_),"Cannot initialize I2S audio");return false;}
  bus.beginTransmission(0x18);bus.write(0x00);bus.write(0x1F);
  if(bus.endTransmission()!=0){i2s_channel_disable(channel);i2s_del_channel(channel);snprintf(error_,sizeof(error_),"Audio reset failed");return false;}
  delay(5);
  // ES8311 slave/Philips16, 16kHz with 4.096MHz MCLK (256fs).
  // Clock/power register values checked against Espressif's ES8311 driver;
  // see THIRD_PARTY_NOTICES.md. Microphone capture is not enabled here.
  const uint8_t registers[][2]={
    {0x44,0x08},{0x44,0x08},{0x01,0x30},{0x02,0x00},{0x03,0x10},{0x16,0x24},{0x04,0x20},{0x05,0x00},
    {0x0B,0x00},{0x0C,0x00},{0x10,0x1F},{0x11,0x7F},{0x00,0x80},{0x01,0x3F},{0x06,0x03},
    {0x07,0x00},{0x08,0xFF},{0x09,0x0C},{0x0A,0x4C},{0x13,0x10},{0x1B,0x0A},{0x1C,0x6A},
    {0x44,0x58},{0x17,0xBF},{0x0E,0x02},{0x12,0x00},{0x14,0x1A},{0x0D,0x01},{0x15,0x40},
    {0x37,0x08},{0x45,0x00},{0x31,0x00},{0x32,0xB0}};
  bool good=true;for(const auto &r:registers){bus.beginTransmission(0x18);bus.write(r[0]);bus.write(r[1]);good=bus.endTransmission()==0&&good;}
  i2s_channel_disable(channel);
  if(!good){i2s_del_channel(channel);snprintf(error_,sizeof(error_),"Audio codec initialization failed");return false;}
  channel_=channel;initialized_=true;return true;
#else
  (void)bus;snprintf(error_,sizeof(error_),"Audio requires the ES3C35P board profile");return false;
#endif
}
bool VoicePlayer::play(fs::FS &card,TwoWire &bus,const char *path,bool navigating,bool enabled,uint8_t volume){
  // Navigation passes active-session state; camera alerts pass a trusted live fix.
  if(!navigating||!enabled||!volume||busy_)return false;
  error_[0]=0;File f=card.open(path,FILE_READ);Wave wave;
  if(!f||!inspect(f,wave)){snprintf(error_,sizeof(error_),"Missing/invalid voice WAV: %s",path);return false;}
#if defined(ARDUINO_ARCH_ESP32) && CONFIG_BOARD_PROFILE == 1
  if(!initialize(bus))return false;
  pcm_=(int16_t*)heap_caps_malloc(wave.bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  if(!pcm_){snprintf(error_,sizeof(error_),"Not enough PSRAM for voice clip");return false;}
  if(!f.seek(wave.offset)){free(pcm_);pcm_=nullptr;return false;}
  uint32_t used=0;while(used<wave.bytes){BackgroundService::run();const uint32_t chunk=std::min<uint32_t>(4096,wave.bytes-used);
    const size_t got=f.read((uint8_t*)pcm_+used,chunk);if(!got||got>chunk){free(pcm_);pcm_=nullptr;snprintf(error_,sizeof(error_),"Voice SD read failed");return false;}used+=got;}
  f.close();samples_=wave.bytes/2;
  const int scale=std::min<uint8_t>(volume,100);for(uint32_t i=0;i<samples_;++i)pcm_[i]=int32_t(pcm_[i])*scale/100;
  stop_=false;busy_=true;
  if(xTaskCreate(worker,"nav-voice",4096,this,2,nullptr)!=pdPASS){busy_=false;free(pcm_);pcm_=nullptr;snprintf(error_,sizeof(error_),"Cannot start voice playback");return false;}
  return true;
#else
  return initialize(bus);
#endif
}
void VoicePlayer::stop(){stop_=true;
#if defined(ARDUINO_ARCH_ESP32) && CONFIG_BOARD_PROFILE == 1
  digitalWrite(CONFIG_AUDIO_AMP_PIN,HIGH); // immediately silence even a queued DMA buffer.
#endif
}
void VoicePlayer::worker(void *context){
#if defined(ARDUINO_ARCH_ESP32) && CONFIG_BOARD_PROFILE == 1
  auto &self=*(VoicePlayer*)context;auto channel=(i2s_chan_handle_t)self.channel_;
  int16_t stereo[512]{};
  if(!self.stop_&&i2s_channel_enable(channel)==ESP_OK){
    size_t sent=0;i2s_channel_write(channel,stereo,sizeof(stereo),&sent,100); // primed silence before unmute
    if(!self.stop_)digitalWrite(CONFIG_AUDIO_AMP_PIN,LOW);
    for(uint32_t i=0;i<self.samples_&&!self.stop_;){
      const uint32_t frames=std::min<uint32_t>(256,self.samples_-i);
      for(uint32_t j=0;j<frames;++j)stereo[2*j]=stereo[2*j+1]=self.pcm_[i+j];
      size_t offset=0;uint8_t stalled=0;while(offset<frames*4&&!self.stop_){sent=0;
        const esp_err_t error=i2s_channel_write(channel,(uint8_t*)stereo+offset,frames*4-offset,&sent,50);
        if((error!=ESP_OK&&error!=ESP_ERR_TIMEOUT)||(!sent&&++stalled>=6)){self.stop_=true;break;}
        if(sent)stalled=0;offset+=sent;}
      i+=frames;
    }
    // Let the final DMA frames drain; bounded and interruptible by Stop.
    memset(stereo,0,sizeof(stereo));for(uint8_t i=0;i<7&&!self.stop_;++i){sent=0;i2s_channel_write(channel,stereo,sizeof(stereo),&sent,50);}
    digitalWrite(CONFIG_AUDIO_AMP_PIN,HIGH);i2s_channel_disable(channel);
  }
  free(self.pcm_);self.pcm_=nullptr;self.busy_=false;vTaskDelete(nullptr);
#else
  (void)context;
#endif
}
