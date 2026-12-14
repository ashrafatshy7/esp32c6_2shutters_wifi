#pragma once
// Runs work from other tasks (the HTTP / WebSocket server) in the main loop, so
// application state is only ever touched from one task (the firmware's rule).
//
// call() waits for the main loop to run the job; the job owns its input and
// output, so a caller that gives up (timeout) never leaves a dangling reference.
// The main loop never waits for another task.

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include <functional>
#include <memory>

namespace sc {

struct BridgeJob {
  std::function<void(BridgeJob&)> fn;
  String in;        // request body / frame
  String out;       // response body / frame
  int status = 500;
  int fd = -1;
  SemaphoreHandle_t done = nullptr;
  ~BridgeJob() {
    if (done) vSemaphoreDelete(done);
  }
};

class MainBridge {
 public:
  bool begin();
  // From another task. Returns the finished job, or nullptr on timeout / overload.
  std::shared_ptr<BridgeJob> call(std::function<void(BridgeJob&)> fn, String in, int fd, uint32_t timeoutMs);
  // From another task, without waiting.
  bool post(std::function<void(BridgeJob&)> fn, int fd);
  // Main loop: runs every queued job.
  void poll();

 private:
  QueueHandle_t queue_ = nullptr;
};

}  // namespace sc
