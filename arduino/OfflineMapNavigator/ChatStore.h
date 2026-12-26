#pragma once
// Saved assistant conversations on the SD card: /chat/c<id>.txt, one file each.
//   line 1:  T|<title>
//   then:    U|<your message>   or   A|<assistant reply>
// Newlines inside a message are written as "\n" and backslashes as "\\".
// The list is built by reading each file's first line, newest (highest id) first.

#include "ChatClient.h"

namespace ChatStore {
constexpr int kMaxListed = 30;
constexpr size_t kTitleSize = 32;

struct Entry {
  uint16_t id;
  char title[kTitleSize];
};
inline Entry entries[kMaxListed];
inline int count = 0;

inline void path(uint16_t id, char *out, size_t size) { snprintf(out, size, "/chat/c%u.txt", unsigned(id)); }

inline void cleanTitle(char *title) {
  for (char *p = title; *p; ++p)
    if (*p == '\n' || *p == '|' || *p == '\r') *p = ' ';
}

// Builds the list from the card.
inline void refresh(bool sdReady) {
  count = 0;
  if (!sdReady || !SD.exists("/chat")) return;
  File dir = SD.open("/chat");
  if (!dir) return;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    if (f.isDirectory()) continue;
    unsigned id = 0;
    if (sscanf(f.name(), "c%u.txt", &id) != 1 || id == 0 || id > 65000) continue;
    char line[kTitleSize + 8] = {0};
    const size_t n = f.readBytesUntil('\n', line, sizeof(line) - 1);
    line[n] = 0;
    Entry e{};
    e.id = uint16_t(id);
    snprintf(e.title, sizeof(e.title), "%s", !strncmp(line, "T|", 2) ? line + 2 : "Conversation");
    for (char *p = e.title; *p; ++p)
      if (*p == '\r') *p = 0;
    // Keep newest first: insert by descending id.
    int at = count < kMaxListed ? count : kMaxListed - 1;
    if (count == kMaxListed && id < entries[kMaxListed - 1].id) continue;
    while (at > 0 && entries[at - 1].id < e.id) {
      entries[at] = entries[at - 1];
      --at;
    }
    entries[at] = e;
    if (count < kMaxListed) ++count;
  }
  dir.close();
}

inline uint16_t nextId(bool sdReady) {
  refresh(sdReady);
  uint16_t top = 0;
  for (int i = 0; i < count; ++i) top = max(top, entries[i].id);
  return uint16_t(top + 1);
}

inline void writeEscaped(File &f, const char *text) {
  for (const char *p = text; *p; ++p) {
    if (*p == '\\') f.print("\\\\");
    else if (*p == '\n') f.print("\\n");
    else if (*p != '\r') f.write((uint8_t)*p);
  }
}

// Writes the open conversation (Chat::messages) under `id`.
inline bool save(uint16_t id, const char *title, bool sdReady) {
  if (!sdReady || !id) return false;
  NetFetch::ensureDirectory("/chat");
  char file[32], temp[40];
  path(id, file, sizeof(file));
  snprintf(temp, sizeof(temp), "%s.tmp", file);
  SD.remove(temp);
  File f = SD.open(temp, FILE_WRITE);
  if (!f) return false;
  char clean[kTitleSize];
  snprintf(clean, sizeof(clean), "%s", title);
  cleanTitle(clean);
  f.printf("T|%s\n", clean);
  for (int i = 0; i < Chat::count; ++i) {
    f.print(Chat::messages[i].user ? "U|" : "A|");
    writeEscaped(f, Chat::messages[i].text);
    f.print("\n");
  }
  f.close();
  SD.remove(file);
  return SD.rename(temp, file);
}

// Loads a conversation into Chat::messages. Returns false when the file is missing.
inline bool load(uint16_t id, char *title, size_t titleSize, bool sdReady) {
  char file[32];
  path(id, file, sizeof(file));
  if (!sdReady || !SD.exists(file)) return false;
  File f = SD.open(file, FILE_READ);
  if (!f) return false;
  Chat::clear();
  title[0] = 0;
  const size_t cap = Chat::kMaxText * 2 + 16;
  char *line = (char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
  char *text = (char *)heap_caps_malloc(Chat::kMaxText + 8, MALLOC_CAP_SPIRAM);
  if (!line || !text) {
    free(line);
    free(text);
    f.close();
    return false;
  }
  while (f.available()) {
    const size_t n = f.readBytesUntil('\n', line, cap - 1);
    line[n] = 0;
    if (!strncmp(line, "T|", 2)) {
      snprintf(title, titleSize, "%s", line + 2);
      continue;
    }
    if (n < 3 || line[1] != '|' || (line[0] != 'U' && line[0] != 'A')) continue;
    size_t w = 0;
    for (const char *p = line + 2; *p && w + 1 < Chat::kMaxText + 8; ++p) {
      if (*p == '\\' && p[1] == 'n') { text[w++] = '\n'; ++p; }
      else if (*p == '\\' && p[1] == '\\') { text[w++] = '\\'; ++p; }
      else if (*p != '\r') text[w++] = *p;
    }
    text[w] = 0;
    Chat::add(line[0] == 'U', text);
  }
  f.close();
  free(line);
  free(text);
  return true;
}

inline void remove(uint16_t id, bool sdReady) {
  char file[32];
  path(id, file, sizeof(file));
  if (sdReady) SD.remove(file);
}

// Changes the title line, keeping the messages.
inline bool rename(uint16_t id, const char *title, bool sdReady) {
  char old[kTitleSize];
  if (!load(id, old, sizeof(old), sdReady)) return false;
  const bool ok = save(id, title[0] ? title : "Conversation", sdReady);
  Chat::clear();
  return ok;
}
}  // namespace ChatStore
