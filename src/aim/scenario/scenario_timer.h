#pragma once

#include <cstdint>

#include "aim/common/simple_types.h"
#include "aim/common/times.h"

namespace aim {

class ScenarioTimer {
 public:
  explicit ScenarioTimer(int replay_fps);

  void StartLoop();

  void OnStartFrame();
  void OnStartRender();

  void SetTargetRenderFps(double render_fps) {
    render_limiter_.SetTargetFps(render_fps);
  }

  bool ShouldRender() const {
    return render_limiter_.ShouldRender(frame_start_time_ns_);
  }

  void PauseRun() {
    run_stopwatch_.Stop();
  }

  void ResumeRun() {
    has_started_run_ = true;
    run_stopwatch_.Start();
  }

  float GetElapsedSeconds() {
    return run_stopwatch_.GetElapsedSeconds();
  }

  i64 GetElapsedMicros() {
    return run_stopwatch_.GetElapsedMicros();
  }

  i64 GetFrameStartNanos() const {
    return frame_start_time_ns_;
  }

  i64 GetElapsedFrameNanos() const {
    return frame_stopwatch_.GetElapsedNanos();
  }

  i64 GetReplayFrameNumber() {
    return has_started_run_ ? replay_frame_number_ : 0;
  }

  bool IsNewReplayFrame() {
    return is_new_replay_frame_;
  }

  u16 GetReplayFps() {
    return replay_fps_;
  }

  const Stopwatch& run_stopwatch() {
    return run_stopwatch_;
  }

  // Returns the time since the last frame.
  float GetDeltaSeconds() {
    return static_cast<float>((frame_start_time_ns_ - previous_frame_start_time_ns_) /
                              1'000'000'000.0);
  }

 private:
  // Stopwatch tracking render time. Can be reset each time scenario resumes.
  Stopwatch frame_stopwatch_;
  // Stopwatch mapping to the time the user would see in the UI.
  Stopwatch run_stopwatch_;

  int replay_fps_;
  i64 replay_micros_per_frame_;

  i64 previous_frame_start_time_ns_ = 0;
  i64 frame_start_time_ns_ = 0;

  i64 replay_frame_number_;
  bool is_new_replay_frame_ = false;

  FrameLimiter render_limiter_;

  bool has_started_run_ = false;
};

}  // namespace aim