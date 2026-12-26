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
  // Microphone: the ES8311 ADC through the same I2S port, 16 kHz mono 16-bit. Recording
  // runs in its own task into PSRAM until micStop() or the time limit.
  bool micStart(TwoWire &bus,uint32_t maxSeconds,int dinPin=-1);
  int micPin=-1; // ES8311 data-out GPIO; -1 uses CONFIG_AUDIO_DIN
  void micStop(){micStop_=true;}
  bool micRecording()const{return micBusy_;}
  uint32_t micLevel()const{return micLevel_;}        // recent peak, 0-32767
  int16_t *micData(uint32_t &samples){samples=micSamples_;return micPcm_;}
  void micRelease();
  // Diagnostic: listens for about a quarter second on one candidate data pin.
  bool micProbe(TwoWire &bus,int dinPin,uint32_t &avgLeft,uint32_t &avgRight,uint32_t &peak);
 private:
  bool initialized_=false;
  void *rx_=nullptr;
  int16_t *micPcm_=nullptr;uint32_t micSamples_=0,micMax_=0;
  std::atomic<bool> micBusy_{false},micStop_{false};
  std::atomic<uint32_t> micLevel_{0};
  bool micOpen(int dinPin);
  static void micWorker(void *context);
  std::atomic<bool> busy_{false},stop_{false};
  int16_t *pcm_=nullptr;uint32_t samples_=0;
  void *channel_=nullptr;
  char error_[72]{};
  bool initialize(TwoWire &bus);
  static void worker(void *context);
};
