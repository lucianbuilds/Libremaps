#pragma once
#include <FS.h>
#include <Wire.h>
#include <atomic>

// WAV bytes are read on the UI thread. Playback owns only its small PCM buffer
// and I2S DMA; the audio task never accesses SD, touch I2C, maps, or GPS.
class VoicePlayer {
 public:
  struct Wave {uint32_t offset=0,bytes=0;};
  static bool inspect(File &file,Wave &wave);
  bool play(fs::FS &card,TwoWire &sharedBus,const char *path,bool navigating,bool enabled,uint8_t volume);
  bool playAlert(fs::FS &card,TwoWire &bus,const char *path,bool live,bool enabled,uint8_t volume){return play(card,bus,path,live,enabled,volume);}
  void stop();
  bool busy()const{return busy_;}
  const char *error()const{return error_;}
 private:
  bool initialized_=false;
  std::atomic<bool> busy_{false},stop_{false};
  int16_t *pcm_=nullptr;uint32_t samples_=0;
  void *channel_=nullptr;
  char error_[72]{};
  bool initialize(TwoWire &bus);
  static void worker(void *context);
};
