#pragma once

#include <span>
#include <string>
#include <vector>

#include "aim/core/stats_manager.h"

namespace aim {

std::vector<double> ComputeRollingAverageScores(std::span<const StatsDbRow> all_stats,
                                                int max_to_show,
                                                int window_size);

void DrawHistoryPlot(const std::string& id,
                     const StatsDetails& details,
                     int max_to_show,
                     double score_target,
                     int moving_average_window = 10);

}  // namespace aim
