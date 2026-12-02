#include "aim/common/times.h"

#include "absl/time/time.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

using namespace aim;

using ::testing::Eq;
using ::testing::StrEq;

TEST(TimesTest, GetHowLongAgoString) {
  // Times in seconds.
  i64 minute = 60;
  i64 hour = minute * 60;
  i64 day = hour * 24;
  i64 week = day * 7;

  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, minute), StrEq("1 minute ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 59), StrEq("Just now"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 2 * minute), StrEq("2 minutes ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, hour), StrEq("1 hour ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 1.5 * hour), StrEq("1 hour ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 2 * hour), StrEq("2 hours ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, day), StrEq("1 day ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 2 * day), StrEq("2 days ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 6 * day + hour * 14), StrEq("6 days ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 7 * day), StrEq("1 week ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 13 * day), StrEq("1 week ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 14 * day), StrEq("2 weeks ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 30 * day), StrEq("4 weeks ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 50 * day), StrEq("7 weeks ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 50 * day), StrEq("7 weeks ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 56 * day), StrEq("8 weeks ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 10 * week), StrEq("2 months ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 45 * week), StrEq("10 months ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 40 * week), StrEq("9 months ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 30 * week), StrEq("6 months ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 52 * week), StrEq("11 months ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 366 * day), StrEq("1 year ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 368 * day), StrEq("1 year ago"));
  EXPECT_THAT(GetHowLongAgoStringFromEpochSeconds(0, 72 * week), StrEq("1.3 years ago"));
}

TEST(TimesTest, EpochSecondsToIsoDate) {
  auto tz = absl::UTCTimeZone();

  i64 sept12 = 1789171200;

  EXPECT_THAT(EpochSecondsToIsoDate(sept12, tz), StrEq("2026-09-12"));
  EXPECT_THAT(EpochSecondsToIsoDate(sept12 + 60, tz), StrEq("2026-09-12"));
  EXPECT_THAT(EpochSecondsToIsoDate(sept12 - 1, tz), StrEq("2026-09-11"));
}

TEST(TimesTest, IsoDateToEpochDays) {
  EXPECT_THAT(IsoDateToEpochDays("2026-09-12"), Eq(20708));
  EXPECT_THAT(IsoDateToEpochDays("2026-09-13"), Eq(20709));
  EXPECT_THAT(IsoDateToEpochDays("2026-09-10"), Eq(20706));
  EXPECT_THAT(IsoDateToEpochDays("20260910"), Eq(0));
}

TEST(TimesTest, FrameLimiterRendersImmediatelyAndIsDriftFree) {
  // 144 FPS -> 6,944,444.444... ns per frame (non-integer microseconds).
  FrameLimiter limiter(144.0);

  // First frame renders immediately at t = 0.
  EXPECT_TRUE(limiter.ShouldRender(0));
  EXPECT_EQ(limiter.TimeUntilNextFrameNanos(0), 0);

  // Simulate 10 seconds of ticks stepping in 50us increments (20k UPS) with
  // render start jitter; verify exact 1440 frames with zero cumulative drift.
  i64 rendered_frames = 0;
  constexpr i64 kStepNs = 50'000;              // 50 us
  constexpr i64 kDurationNs = 10'000'000'000;  // 10 s
  for (i64 now_ns = 0; now_ns < kDurationNs; now_ns += kStepNs) {
    if (limiter.ShouldRender(now_ns)) {
      rendered_frames++;
      // Simulate swapchain acquire taking 15us before marking render started.
      limiter.OnFrameRendered(now_ns + 15'000);
    }
  }
  EXPECT_EQ(rendered_frames, 1440);
}

TEST(TimesTest, FrameLimiterRecoversSmallOvershootAndResyncsAfterStall) {
  // 100 FPS -> 10,000,000 ns (10ms) per frame.
  FrameLimiter limiter(100.0);

  EXPECT_TRUE(limiter.ShouldRender(0));
  limiter.OnFrameRendered(0);

  // Not ready at 9.999ms.
  EXPECT_FALSE(limiter.ShouldRender(9'999'999));
  EXPECT_EQ(limiter.TimeUntilNextFrameNanos(9'000'000), 1'000'000);

  // Small overshoot: frame 1 renders 3ms late at 13ms -> next deadline stays at 20ms.
  EXPECT_TRUE(limiter.ShouldRender(13'000'000));
  limiter.OnFrameRendered(13'000'000);
  EXPECT_FALSE(limiter.ShouldRender(19'999'999));
  EXPECT_TRUE(limiter.ShouldRender(20'000'000));

  // Large stall: 55ms (> 1 full frame behind 20ms) -> resyncs to 65ms, no catch-up burst.
  EXPECT_TRUE(limiter.ShouldRender(55'000'000));
  limiter.OnFrameRendered(55'000'000);
  EXPECT_FALSE(limiter.ShouldRender(55'000'001));
  EXPECT_FALSE(limiter.ShouldRender(64'999'999));
  EXPECT_TRUE(limiter.ShouldRender(65'000'000));
}

TEST(TimesTest, FrameLimiterDoesNotAdvanceWhenRenderSkipped) {
  FrameLimiter limiter(100.0);
  limiter.OnFrameRendered(0);

  // Deadline reached at 10ms, but caller doesn't call OnFrameRendered (e.g. swapchain busy).
  EXPECT_TRUE(limiter.ShouldRender(10'000'000));
  // Next tick should still be eligible to render immediately.
  EXPECT_TRUE(limiter.ShouldRender(10'100'000));
}

TEST(TimesTest, FrameLimiterSetTargetFpsPreservesPhaseIfUnchanged) {
  FrameLimiter limiter(100.0);
  limiter.OnFrameRendered(0);

  // Calling SetTargetFps with the same value preserves existing deadline (10ms).
  limiter.SetTargetFps(100.0);
  EXPECT_FALSE(limiter.ShouldRender(5'000'000));

  // Changing FPS resets so the new rate takes effect immediately.
  limiter.SetTargetFps(200.0);
  EXPECT_TRUE(limiter.ShouldRender(5'000'000));
  limiter.OnFrameRendered(5'000'000);
  EXPECT_FALSE(limiter.ShouldRender(9'999'999));
  EXPECT_TRUE(limiter.ShouldRender(10'000'000));
}
