#include "MainBridge.h"

#include "Log.h"

namespace sc {
namespace {
constexpr UBaseType_t kDepth = 16;
using Holder = std::shared_ptr<BridgeJob>;
}  // namespace

bool MainBridge::begin() {
  queue_ = xQueueCreate(kDepth, sizeof(Holder*));
  return queue_ != nullptr;
}

std::shared_ptr<BridgeJob> MainBridge::call(std::function<void(BridgeJob&)> fn, String in, int fd, uint32_t timeoutMs) {
  if (!queue_) return nullptr;
  auto job = std::make_shared<BridgeJob>();
  job->fn = std::move(fn);
  job->in = std::move(in);
  job->fd = fd;
  job->done = xSemaphoreCreateBinary();
  if (!job->done) return nullptr;
  Holder* h = new (std::nothrow) Holder(job);
  if (!h) return nullptr;
  if (xQueueSend(queue_, &h, pdMS_TO_TICKS(200)) != pdTRUE) {
    delete h;
    return nullptr;
  }
  if (xSemaphoreTake(job->done, pdMS_TO_TICKS(timeoutMs)) != pdTRUE) return nullptr;
  return job;
}

bool MainBridge::post(std::function<void(BridgeJob&)> fn, int fd) {
  if (!queue_) return false;
  auto job = std::make_shared<BridgeJob>();
  job->fn = std::move(fn);
  job->fd = fd;
  Holder* h = new (std::nothrow) Holder(job);
  if (!h) return false;
  if (xQueueSend(queue_, &h, pdMS_TO_TICKS(200)) != pdTRUE) {
    delete h;
    return false;
  }
  return true;
}

void MainBridge::poll() {
  if (!queue_) return;
  Holder* h = nullptr;
  // A bounded number per pass keeps the shutters and buttons serviced.
  for (int i = 0; i < 8 && xQueueReceive(queue_, &h, 0) == pdTRUE; ++i) {
    BridgeJob& job = **h;
    job.fn(job);
    if (job.done) xSemaphoreGive(job.done);
    delete h;  // the waiting caller keeps its own reference
  }
}

}  // namespace sc
