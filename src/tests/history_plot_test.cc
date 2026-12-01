#include "aim/ui/stats/history_plot.h"

#include <vector>

#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace aim {
namespace {

using ::testing::DoubleNear;
using ::testing::ElementsAre;
using ::testing::IsEmpty;

std::vector<StatsDbRow> MakeRows(const std::vector<float>& scores) {
  std::vector<StatsDbRow> rows;
  rows.reserve(scores.size());
  for (float score : scores) {
    StatsDbRow row;
    row.score = score;
    rows.push_back(row);
  }
  return rows;
}

TEST(HistoryPlotTest, ComputeRollingAverageScores_EmptyAndInvalidArgs) {
  auto rows = MakeRows({10.0f, 20.0f, 30.0f});
  EXPECT_THAT(ComputeRollingAverageScores({}, 10, 5), IsEmpty());
  EXPECT_THAT(ComputeRollingAverageScores(rows, 0, 5), IsEmpty());
  EXPECT_THAT(ComputeRollingAverageScores(rows, 10, 0), IsEmpty());
}

TEST(HistoryPlotTest, ComputeRollingAverageScores_FewerThanWindow) {
  auto rows = MakeRows({10.0f, 20.0f, 30.0f});
  EXPECT_THAT(ComputeRollingAverageScores(rows, 10, 5),
              ElementsAre(DoubleNear(10.0, 1e-6), DoubleNear(15.0, 1e-6), DoubleNear(20.0, 1e-6)));
}

TEST(HistoryPlotTest, ComputeRollingAverageScores_LastFiveWindow) {
  auto rows = MakeRows({10.0f, 20.0f, 30.0f, 40.0f, 50.0f, 60.0f, 70.0f});
  EXPECT_THAT(ComputeRollingAverageScores(rows, 10, 5),
              ElementsAre(DoubleNear(10.0, 1e-6),
                          DoubleNear(15.0, 1e-6),
                          DoubleNear(20.0, 1e-6),
                          DoubleNear(25.0, 1e-6),
                          DoubleNear(30.0, 1e-6),
                          DoubleNear(40.0, 1e-6),
                          DoubleNear(50.0, 1e-6)));
}

TEST(HistoryPlotTest, ComputeRollingAverageScores_UsesPriorHistoryWhenCroppedByMaxToShow) {
  auto rows = MakeRows({10.0f, 20.0f, 30.0f, 40.0f, 50.0f, 60.0f, 70.0f});
  // Only last 3 runs are shown (50, 60, 70), but their 5-run averages still use earlier runs.
  EXPECT_THAT(ComputeRollingAverageScores(rows, 3, 5),
              ElementsAre(DoubleNear(30.0, 1e-6), DoubleNear(40.0, 1e-6), DoubleNear(50.0, 1e-6)));
}

TEST(HistoryPlotTest, ComputeRollingAverageScores_CroppedWithPartialPriorHistory) {
  auto rows = MakeRows({10.0f, 20.0f, 30.0f, 40.0f});
  // Last 2 runs shown (indices 2 and 3), windows are [0..2] (avg 20) and [0..3] (avg 25).
  EXPECT_THAT(ComputeRollingAverageScores(rows, 2, 5),
              ElementsAre(DoubleNear(20.0, 1e-6), DoubleNear(25.0, 1e-6)));
}

}  // namespace
}  // namespace aim
