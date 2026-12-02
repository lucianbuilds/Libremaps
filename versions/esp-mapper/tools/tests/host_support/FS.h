#pragma once

// In-memory SD substitute: modes, byte offsets, partial writes and rename
// failures match the operations used by the real ESP32 FS interface.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#define FILE_READ "r"
#define FILE_WRITE "w"
#define FILE_APPEND "a"

namespace fs {
enum SeekMode { SeekSet = 0, SeekCur = 1, SeekEnd = 2 };
class FS;
struct HostNode { std::vector<uint8_t> bytes; };
struct HostHandle {
  std::shared_ptr<HostNode> node;
  FS *filesystem = nullptr;
  size_t position = 0;
  bool writable = false;
  bool append = false;
  bool closed = false;
};
class File {
 public:
  File() = default;
  explicit File(std::shared_ptr<HostHandle> handle) : handle_(std::move(handle)) {}
  explicit operator bool() const { return handle_ && !handle_->closed; }
  int available() const {
    return *this && handle_->position < handle_->node->bytes.size()
      ? static_cast<int>(handle_->node->bytes.size() - handle_->position) : 0;
  }
  int read() { uint8_t value=0;return read(&value,1)==1?value:-1; }
  int peek() const {
    return available() ? handle_->node->bytes[handle_->position] : -1;
  }
  size_t read(uint8_t *out, size_t count);
  size_t readBytes(char *out, size_t count) { return read(reinterpret_cast<uint8_t *>(out), count); }
  size_t readBytesUntil(char delimiter, char *out, size_t capacity) {
    size_t used = 0;
    while (available() && used < capacity) {
      const int value = read();
      if(value<0)break;
      if (value == delimiter) break;
      out[used++] = static_cast<char>(value);
    }
    return used;
  }
  bool seek(uint32_t offset, SeekMode mode = SeekSet) {
    if (!*this) return false;
    size_t position = offset;
    if (mode == SeekCur) position += handle_->position;
    else if (mode == SeekEnd) position += handle_->node->bytes.size();
    if (position > handle_->node->bytes.size()) return false;
    handle_->position = position; return true;
  }
  size_t position() const { return *this ? handle_->position : static_cast<size_t>(-1); }
  size_t size() const { return *this ? handle_->node->bytes.size() : 0; }
  void flush() {}
  void close() { if (handle_) handle_->closed = true; handle_.reset(); }
  size_t write(const uint8_t *data, size_t count);
  size_t write(uint8_t value) { return write(&value, 1); }
 private:
  std::shared_ptr<HostHandle> handle_;
};

class FS {
 public:
  size_t failNextWrite = std::numeric_limits<size_t>::max();
  // Persistent read failure: available()/size() remain positive, but reads
  // stop advancing. This reproduces a loose/damaged SD card, not clean EOF.
  size_t failReadAfter = std::numeric_limits<size_t>::max();
  unsigned failedReadAttempts = 0;
  std::string failRenameTarget;
  std::string failRemovePath;
  File open(const char *path, const char *mode = FILE_READ, bool = false) {
    const std::string key(path);
    const bool writable = std::strchr(mode, 'w') || std::strchr(mode, 'a') || std::strchr(mode, '+');
    auto found = nodes_.find(key);
    if (found == nodes_.end()) {
      if (!writable) return File{};
      found = nodes_.emplace(key, std::make_shared<HostNode>()).first;
    }
    if (std::strchr(mode, 'w')) found->second->bytes.clear();
    auto handle = std::make_shared<HostHandle>();
    handle->node = found->second; handle->filesystem = this;
    handle->writable = writable; handle->append = std::strchr(mode, 'a') != nullptr;
    if (handle->append) handle->position = handle->node->bytes.size();
    return File{std::move(handle)};
  }
  bool exists(const char *path) const { return nodes_.count(path) || directories_.count(path); }
  bool mkdir(const char *path) { directories_.insert(path); return true; }
  bool remove(const char *path) {
    if (failRemovePath == path) { failRemovePath.clear(); return false; }
    return nodes_.erase(path) != 0;
  }
  bool rename(const char *from, const char *to) {
    if (failRenameTarget == to) { failRenameTarget.clear(); return false; }
    auto found = nodes_.find(from);
    if (found == nodes_.end() || nodes_.count(to)) return false;
    nodes_.emplace(to, found->second); nodes_.erase(found); return true;
  }
  void put(const std::string &path, const std::string &bytes) {
    putBytes(path, std::vector<uint8_t>(bytes.begin(), bytes.end()));
  }
  void putBytes(const std::string &path, const std::vector<uint8_t> &bytes) {
    auto node = std::make_shared<HostNode>(); node->bytes = bytes; nodes_[path] = std::move(node);
  }
  std::string bytes(const std::string &path) const {
    const auto found = nodes_.find(path);
    if (found == nodes_.end()) return {};
    return std::string(found->second->bytes.begin(), found->second->bytes.end());
  }
 private:
  std::unordered_map<std::string, std::shared_ptr<HostNode>> nodes_;
  std::set<std::string> directories_;
};

inline size_t File::read(uint8_t *out,size_t count) {
  if(!*this)return 0;
  FS &filesystem=*handle_->filesystem;
  if(!filesystem.failReadAfter){
    if(++filesystem.failedReadAttempts>1000)throw std::runtime_error("Reader loops forever after SD failure");
    return 0;
  }
  const size_t used=std::min(std::min(count,static_cast<size_t>(available())),filesystem.failReadAfter);
  if(used)std::memcpy(out,handle_->node->bytes.data()+handle_->position,used);
  if(filesystem.failReadAfter!=std::numeric_limits<size_t>::max())filesystem.failReadAfter-=used;
  handle_->position+=used;return used;
}
inline size_t File::write(const uint8_t *data, size_t count) {
  if (!*this || !handle_->writable) return 0;
  FS &filesystem = *handle_->filesystem;
  const size_t quota = filesystem.failNextWrite;
  filesystem.failNextWrite = std::numeric_limits<size_t>::max();
  count = std::min(count, quota);
  if (handle_->append) handle_->position = handle_->node->bytes.size();
  const size_t end = handle_->position + count;
  if (end > handle_->node->bytes.size()) handle_->node->bytes.resize(end);
  if (count) std::memcpy(handle_->node->bytes.data() + handle_->position, data, count);
  handle_->position = end; return count;
}
} // namespace fs

using fs::File;
using fs::FS;
using fs::SeekSet;
using fs::SeekCur;
using fs::SeekEnd;
