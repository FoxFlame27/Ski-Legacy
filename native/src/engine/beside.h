// Work done beside the game: a worker thread makes models and pictures with a device that only takes orders
// (gfx/defer_device), the main thread sends them to the graphics card a little in every frame. One piece of work at a time:
// the other cores are the game's.
#pragma once
#include "core/log.h"
#include "engine/shadow_shell.h"
#include "gfx/defer_device.h"
#include <chrono>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <string>

namespace sl {

class Beside {
public:
  explicit Beside(gfx::Device& real) : real_(real) {}
  ~Beside() { wait(); }
  /// work: on the worker; done: on the main thread, once all it made lies on the graphics card. A name twice: only once
  void add(const std::string& name, std::function<void(gfx::DeferDevice&)> work, std::function<void()> done, bool log = true) {
    if (has(name)) return;
    q_.push_back(std::make_shared<Job>());
    Job& j = *q_.back();
    j.name = name; j.log = log; j.work = std::move(work); j.done = std::move(done);
    if (q_.size() == 1) begin(j);
  }
  bool has(const std::string& name) const { for (const auto& j : q_) if (j->name == name) return true; return false; }
  /// (every frame)
  void bring(double seconds = 0.0015, size_t bytes = size_t(2) << 20) {
    if (q_.empty()) return;
    const std::shared_ptr<Job> j = q_.front();
    if (!j->dev) { begin(*j); return; }
    if (j->job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    if (!j->dev->bring(seconds, bytes)) return;
    q_.pop_front();
    end(*j);
    if (!q_.empty() && !q_.front()->dev) begin(*q_.front());
  }
  /// needed now: finished here, whatever is left of it
  void finish(const std::string& name) {
    for (size_t i = 0; i < q_.size(); i++) if (q_[i]->name == name) {
      const std::shared_ptr<Job> j = q_[i];
      q_.erase(q_.begin() + long(i));
      if (!j->dev) begin(*j);
      j->job.wait();
      j->dev->bring(1e9, ~size_t(0) >> 1);
      end(*j);
      return;
    }
  }
  /// (before something the work reads goes away) nothing of it is kept
  void wait() {
    for (auto& j : q_) if (j->job.valid()) j->job.wait();
    q_.clear();
  }
  bool idle() const { return q_.empty(); }

private:
  struct Job {
    std::string name;
    std::function<void(gfx::DeferDevice&)> work;
    std::function<void()> done, shells;
    std::unique_ptr<gfx::DeferDevice> dev;
    double ms = 0;
    bool log = true;
    std::future<void> job;
  };
  void begin(Job& j) {
    j.dev = std::make_unique<gfx::DeferDevice>(real_);
    j.job = std::async(std::launch::async, [&j] {
      const auto t0 = std::chrono::steady_clock::now();
      shells::holdBegin();
      j.work(*j.dev);
      j.shells = shells::holdEnd();
      j.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    });
  }
  void end(Job& j) {
    if (j.shells) j.shells();
    if (j.done) j.done();
    if (j.log) SL_INFO("beside the game: %s (%.0f ms on a worker)", j.name.c_str(), j.ms);
  }
  gfx::Device& real_;
  std::deque<std::shared_ptr<Job>> q_;
};

} // namespace sl
