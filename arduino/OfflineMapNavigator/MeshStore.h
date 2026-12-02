#pragma once
#include <FS.h>
#include "MeshtasticClient.h"

// Optional plaintext local journal; no radio configuration/key material.
// Fixed, checksummed records permit bounded tail loading without scanning the
// whole chat history. Pending records restored after reboot are NEVER resent.
class MeshStore {
 public:
  explicit MeshStore(fs::FS &card):card_(card){}
  bool load(MeshtasticClient &client);
  bool append(const MeshtasticClient::Message &message);
  const char *error()const{return error_;}
  static constexpr uint16_t RecordBytes=320;
 private:
  fs::FS &card_;char error_[88]{};bool writable_=true;
  bool fail(const char *message);
};
