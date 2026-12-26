#pragma once
// Writes small files to the SD card from a task on the other processor core. A save takes 300 to 500 ms;
// in the main loop it stopped the screen and the timers for that long, again and again during a workout.
//
// Use from the main loop only: when busy() is false, fill `job` and call start(). The task owns `job` until
// busy() is false again. Call wait() before reading, renaming or deleting a file that a job may be writing.
#include <Arduino.h>
#include <atomic>

namespace cardwriter {
struct Job {
  const char *appendPath, *writePath;  // must stay valid until the job is done
  char append[800], write[720];        // text added to the first file, and the new contents of the second
  uint16_t appendLen, writeLen;        // 0: leave that file alone
};
Job job;
std::atomic<bool> running{false};
TaskHandle_t task = nullptr;

inline bool busy() { return running; }
inline void wait() { while (running) delay(2); }
inline void writeFiles() {
  if (job.appendLen) {
    File f = SD.open(job.appendPath, FILE_APPEND);
    if (f) { f.write((const uint8_t *)job.append, job.appendLen); f.close(); }
  }
  if (job.writeLen) {
    File f = SD.open(job.writePath, FILE_WRITE);
    if (f) { f.write((const uint8_t *)job.write, job.writeLen); f.close(); }
  }
  job.appendLen = job.writeLen = 0;
}
inline void worker(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    writeFiles();
    running = false;
  }
}
inline void start() {
  if (!task && xTaskCreatePinnedToCore(worker, "card-write", 6144, nullptr, 1, &task, 0) != pdPASS) task = nullptr;
  if (!task) { writeFiles(); return; }  // no memory for the task: write here
  running = true;
  xTaskNotifyGive(task);
}
// Adds one line to job.append. Returns false when it does not fit.
inline bool addPoint(long latE6, long lonE6, int alt, unsigned long sec) {
  const int room = sizeof(job.append) - job.appendLen;
  const int n = snprintf(job.append + job.appendLen, room, "%ld,%ld,%d,%lu\n", latE6, lonE6, alt, sec);
  if (n <= 0 || n >= room) return false;
  job.appendLen += n;
  return true;
}
}  // namespace cardwriter
