#include "aim/scenario/replay.h"

#include <cstdint>
#include <limits>
#include <vector>

#include "aim/core/target.h"
#include "gtest/gtest.h"

using namespace aim;

TEST(ReplayTest, DefaultReplayDurationIsZeroNotNaN) {
  Replay replay;
  EXPECT_EQ(replay.replay_fps, 0);
  EXPECT_EQ(replay.num_targets, 0);
  EXPECT_FLOAT_EQ(replay.GetDurationSeconds(), 0.0f);
}

TEST(ReplayTest, RecorderHandlesInvalidAndOverflowingParametersSafely) {
  Room room;

  // Negative duration must not underflow size_t in resize().
  {
    ReplayRecorder recorder("Test",
                            room,
                            ShotType::kClickSingle,
                            /*replay_fps=*/120,
                            /*duration_seconds=*/-10,
                            3,
                            true,
                            true);
    ASSERT_NE(recorder.replay(), nullptr);
    EXPECT_TRUE(recorder.replay()->pitch_yaws.empty());
    EXPECT_TRUE(recorder.replay()->target_data.empty());
  }

  // Zero duration and zero fps must leave buffers empty.
  {
    ReplayRecorder recorder("Test", room, ShotType::kClickSingle, 0, 60, 3, true, false);
    EXPECT_TRUE(recorder.replay()->pitch_yaws.empty());
    EXPECT_TRUE(recorder.replay()->target_data.empty());
  }

  // Negative or > UINT16_MAX num_targets must be rejected cleanly.
  {
    ReplayRecorder recorder("Test", room, ShotType::kClickSingle, 120, 10, -5, true, false);
    EXPECT_TRUE(recorder.replay()->pitch_yaws.empty());
    EXPECT_TRUE(recorder.replay()->target_data.empty());
  }
  {
    ReplayRecorder recorder(
        "Test", room, ShotType::kClickSingle, 120, 10, 70000, /*requires_per_frame=*/false, false);
    EXPECT_TRUE(recorder.replay()->pitch_yaws.empty());
    EXPECT_EQ(recorder.replay()->num_targets, 0);
  }

  // Huge duration that would overflow 32-bit int must be capped safely without OOM/crash.
  {
    ReplayRecorder recorder("Test",
                            room,
                            ShotType::kClickSingle,
                            /*replay_fps=*/250,
                            std::numeric_limits<i32>::max(),
                            /*num_targets=*/100,
                            /*requires_per_frame=*/true,
                            false);
    EXPECT_EQ(recorder.replay()->pitch_yaws.size(), kMaxReplayFrames);
    // 60000 * 100 = 6,000,000 > kMaxReplayTargetDataEntries, so per-frame target data is skipped.
    EXPECT_TRUE(recorder.replay()->target_data.empty());
  }
}

TEST(ReplayTest, SnapshotTargetsAndSetPitchYawRejectOutOfBoundsAndNegativeFrames) {
  Room room;
  ReplayRecorder recorder("Test",
                          room,
                          ShotType::kClickSingle,
                          /*replay_fps=*/10,
                          /*duration_seconds=*/2,
                          /*num_targets=*/2,
                          /*requires_per_frame=*/true,
                          /*record_camera_position=*/true);

  Target t;
  t.id = 1;
  t.radius = 2.5f;
  t.position = glm::vec3(1.0f, 2.0f, 3.0f);
  recorder.AddTarget(0, t);
  std::vector<Target> targets = {t};

  // Negative frame numbers (previously caused heap buffer underflow at frame -1).
  recorder.SnapshotTargets(-1, targets);
  recorder.SnapshotTargets(-100, targets);
  recorder.SnapshotTargets(std::numeric_limits<i64>::min(), targets);
  recorder.SetPitchYaw(-1, 0.5f, 0.5f);
  recorder.SetPitchYaw(std::numeric_limits<i64>::min(), 0.5f, 0.5f);

  // Huge/overflowing frame numbers (previously could wrap signed 32-bit int).
  recorder.SnapshotTargets(std::numeric_limits<i64>::max(), targets);
  recorder.SnapshotTargets(int64_t{1} << 31, targets);
  recorder.SnapshotTargets(int64_t{1} << 32, targets);
  recorder.SetPitchYaw(int64_t{1} << 32, 0.5f, 0.5f);

  // Valid frame 0 still records normally.
  recorder.SnapshotTargets(0, targets);
  recorder.SetPitchYaw(0, 0.25f, -0.5f);

  ASSERT_EQ(recorder.replay()->pitch_yaws.size(), 20u);
  EXPECT_FLOAT_EQ(recorder.replay()->pitch_yaws[0].pitch, 0.25f);
  EXPECT_FLOAT_EQ(recorder.replay()->pitch_yaws[0].yaw, -0.5f);

  ASSERT_EQ(recorder.replay()->target_data.size(), 40u);
  EXPECT_FLOAT_EQ(recorder.replay()->target_data[0].radius, 2.5f);
  EXPECT_FLOAT_EQ(recorder.replay()->target_data[0].position.x, 1.0f);
}
