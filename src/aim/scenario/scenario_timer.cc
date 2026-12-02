#include "scenario_timer.h"

namespace aim {

ScenarioTimer::ScenarioTimer(int replay_fps) : replay_fps_(replay_fps > 0 ? replay_fps : 240) {
  float replay_seconds_per_frame = 1.0f / static_cast<float>(replay_fps_);
  replay_micros_per_frame_ = std::max<i64>(1, static_cast<i64>(replay_seconds_per_frame * 1000000));

  // Initialize to non zero number so first frame is considered a new frame.
  replay_frame_number_ = 1000;
}

void ScenarioTimer::StartLoop() {
  frame_stopwatch_.Start();
  i64 now_ns = frame_stopwatch_.GetElapsedNanos();
  previous_frame_start_time_ns_ = now_ns;
  frame_start_time_ns_ = now_ns;
  render_limiter_.Reset();
}

void ScenarioTimer::OnStartFrame() {
  i64 new_replay_frame_number = run_stopwatch_.GetElapsedMicros() / replay_micros_per_frame_;
  is_new_replay_frame_ = new_replay_frame_number != replay_frame_number_;
  replay_frame_number_ = new_replay_frame_number;

  previous_frame_start_time_ns_ = frame_start_time_ns_;
  frame_start_time_ns_ = frame_stopwatch_.GetElapsedNanos();
}

void ScenarioTimer::OnStartRender() {
  render_limiter_.OnFrameRendered(frame_stopwatch_.GetElapsedNanos());
}

}  // namespace aim