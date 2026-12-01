#include "history_plot.h"

#include <algorithm>
#include <cassert>

#include "absl/cleanup/cleanup.h"
#include "aim/common/collections.h"
#include "aim/common/imgui_ext.h"
#include "aim/common/implot_ext.h"
#include "aim/common/times.h"
#include "aim/common/util.h"
#include "imgui.h"
#include "implot.h"

namespace aim {
namespace {
const ImVec4 kTopThresholdColor(0.9, 0.2, 0.4, 0.9);
const ImVec4 kMidThresholdColor(0.4, 0.4, 0.5, 0.7);
const ImVec4 kMovingAverageColor(0.35, 0.58, 0.44, 0.7);
// const ImVec4 kBrightGreen(0.35, 0.8, 0.5, 0.9);
}  // namespace

std::vector<double> ComputeRollingAverageScores(std::span<const StatsDbRow> all_stats,
                                                int max_to_show,
                                                int window_size) {
  if (all_stats.empty() || max_to_show <= 0 || window_size <= 0) {
    return {};
  }

  int total = static_cast<int>(all_stats.size());
  int num_shown = std::min(total, max_to_show);
  int start_index = total - num_shown;
  int first_needed = std::max(0, start_index - window_size + 1);

  std::vector<double> averages;
  averages.reserve(num_shown);

  double window_sum = 0.0;
  int window_start = first_needed;
  for (int i = first_needed; i < total; ++i) {
    window_sum += all_stats[i].score;
    while (i - window_start + 1 > window_size) {
      window_sum -= all_stats[window_start].score;
      ++window_start;
    }
    if (i >= start_index) {
      int count = i - window_start + 1;
      averages.push_back(window_sum / count);
    }
  }

  return averages;
}

void DrawHistoryPlot(const std::string& id,
                     const StatsDetails& details,
                     int max_to_show,
                     double score_target,
                     int moving_average_window) {
  ImGui::IdGuard cid(id);
  if (details.scores.size() < 2) {
    return;
  }

  auto crust = HexToImColor("#181926");
  ImPlot::PushStyleColor(ImPlotCol_PlotBg, crust.Value);
  ImPlot::PushStyleVar(ImPlotStyleVar_PlotPadding, ImVec2(0, 0));
  auto style_cleanup = absl::MakeCleanup([]() {
    ImPlot::PopStyleColor(1);
    ImPlot::PopStyleVar(1);
  });
  ImPlotFlags plot_flags = ImPlotFlags_NoTitle | ImPlotFlags_NoLegend | ImPlotFlags_NoMenus |
                           ImPlotFlags_NoBoxSelect | ImPlotFlags_NoMouseText;
  if (!ImPlot::BeginPlot("##ScoreHistory", ImVec2(-1, 0), plot_flags)) {
    return;
  }

  std::span<const StatsDbRow> stats = std::span(details.all_stats);
  if (stats.size() > max_to_show) {
    // Take the last n items.
    stats = stats.subspan(stats.size() - max_to_show, max_to_show);
  }

  int start_index = static_cast<int>(details.all_stats.size() - stats.size());
  std::vector<double> rolling_averages;
  if (moving_average_window > 1) {
    rolling_averages =
        ComputeRollingAverageScores(details.all_stats, max_to_show, moving_average_window);
  }

  double high_score =
      std::max<double>(details.previous_high_score_stats.score, details.stats.score);
  float min_score = high_score + 1;
  for (const auto& row : stats) {
    float score = row.score;
    min_score = std::min(score, min_score);
  }
  for (double avg_score : rolling_averages) {
    min_score = std::min(static_cast<float>(avg_score), min_score);
  }

  auto axis_flags =
      ImPlotAxisFlags_NoDecorations | ImPlotAxisFlags_NoHighlight | ImPlotAxisFlags_NoSideSwitch;
  ImPlot::SetupAxis(ImAxis_X1, "Run number", axis_flags);
  ImPlot::SetupAxis(ImAxis_Y1, "Score", axis_flags);

  ImPlot::SetupAxisLimits(ImAxis_X1, 0.5, stats.size() + 0.5, ImPlotCond_Always);

  double top_score = std::max(score_target, high_score);
  float score_range = abs(top_score - min_score);
  float vertical_padding = score_range * 0.05;
  ImPlot::SetupAxisLimits(
      ImAxis_Y1, min_score - vertical_padding, top_score + vertical_padding, ImPlotCond_Always);

  struct PlotData {
    std::span<const StatsDbRow> rows;
  };
  PlotData plot_data;
  plot_data.rows = stats;

  auto point_getter = [](int idx, void* data_ptr) {
    PlotData data = *((PlotData*)data_ptr);
    return ImPlotPoint(idx + 1, data.rows[idx].score);
  };

  ImPlot::DragLineY(0, &high_score, kTopThresholdColor, 1.0f, ImPlotDragToolFlags_NoInputs);
  if (score_target > 0) {
    ImPlot::DragLineY(1, &score_target, kMidThresholdColor, 1.0f, ImPlotDragToolFlags_NoInputs);
  }

  // ImPlot::PlotShaded("Score History", times.data(), scores.data(), scores.size(), 0);
  ImPlot::PlotLineG("Scores", point_getter, &plot_data, stats.size());
  ImPlotSpec spec;
  spec.Marker = ImPlotMarker_Circle;
  spec.MarkerSize = 3.0f;
  spec.MarkerFillColor = IMPLOT_AUTO_COL;
  spec.MarkerLineColor = IMPLOT_AUTO_COL;
  spec.LineWeight = IMPLOT_AUTO;
  ImPlot::PlotScatterG("ScorePoint", point_getter, &plot_data, stats.size(), spec);

  bool show_avg = kIsDebugBuild && rolling_averages.size() >= 10;
  bool show_avg_hover = false;
  if (show_avg) {
    ImPlotSpec avg_spec;
    avg_spec.LineColor = kMovingAverageColor;
    avg_spec.LineWeight = 2.0f;
    ImPlot::PlotLine("MovingAverage",
                     rolling_averages.data(),
                     static_cast<int>(rolling_averages.size()),
                     1.0,
                     1.0,
                     avg_spec);
  }

  if (ImPlot::IsPlotHovered()) {
    ImPlotPoint mouse_pos = ImPlot::GetPlotMousePos(ImAxis_X1, ImAxis_Y1);

    float plot_index = mouse_pos.x;
    int closest_index = std::round(plot_index) - 1;
    if (IsValidIndex(stats, closest_index)) {
      float x_val = closest_index + 1;
      const auto& row = stats[closest_index];
      float score = row.score;
      bool has_avg = show_avg && IsValidIndex(rolling_averages, closest_index);
      float avg_score = has_avg ? static_cast<float>(rolling_averages[closest_index]) : 0.0f;
      int avg_count = std::min(start_index + closest_index + 1, moving_average_window);

      float vertical_distance = abs(score - mouse_pos.y) / score;

      if (ImPlot::IsPointNearMouse(mouse_pos, x_val, score, 20)) {
        ImGui::BeginTooltip();

        if (score < high_score) {
          float diff_percent = (high_score - score) / high_score;
          ImGui::TextFmt(
              "{} (-{}%)", MaybeIntToString(score, 2), MaybeIntToString(diff_percent * 100, 1));
        } else {
          ImGui::TextFmt("{} (High)", MaybeIntToString(score, 2));
        }

        if (has_avg) {
          ImGui::TextFmt("Rolling avg: {}", MaybeIntToString(avg_score, 2));
        }

        std::string time_ago =
            GetHowLongAgoStringFromEpochSeconds(GetNowEpochSeconds(), row.epoch_seconds);
        ImGui::Text(time_ago);

        ImGui::TextFmt("{}cm", MaybeIntToString(row.mm_per_360 / 10.0f, 1));

        ImGui::EndTooltip();

        ImPlotSpec spec;
        spec.Marker = ImPlotMarker_Circle;
        spec.MarkerSize = 4.0f;
        spec.MarkerFillColor = ImVec4(1, 0, 0, 1);
        spec.MarkerLineColor = ImVec4(1, 0, 0, 1);
        spec.LineWeight = IMPLOT_AUTO;
        ImPlot::PlotScatter("MouseDot", &x_val, &score, 1, spec);
      } else if (show_avg_hover && has_avg &&
                 ImPlot::IsPointNearMouse(mouse_pos, x_val, avg_score, 15)) {
        ImGui::BeginTooltip();
        ImGui::TextFmt("Last {} avg: {}", avg_count, MaybeIntToString(avg_score, 2));
        ImGui::EndTooltip();

        ImPlotSpec avg_dot_spec;
        avg_dot_spec.Marker = ImPlotMarker_Circle;
        avg_dot_spec.MarkerSize = 4.0f;
        avg_dot_spec.MarkerFillColor = kMovingAverageColor;
        avg_dot_spec.MarkerLineColor = kMovingAverageColor;
        avg_dot_spec.LineWeight = IMPLOT_AUTO;
        ImPlot::PlotScatter("MovingAverageDot", &x_val, &avg_score, 1, avg_dot_spec);
      } else {
        // See if it is near one of the drag lines and show the tooltip if so.
        ImPlotPoint threshold = ImPlot::GetPlotDistanceFromPixels(10);
        ImPlotSpec spec;
        spec.Marker = ImPlotMarker_Circle;
        spec.MarkerSize = 3.0f;
        spec.MarkerFillColor = kTopThresholdColor;
        spec.MarkerLineColor = kTopThresholdColor;
        spec.LineWeight = IMPLOT_AUTO;
        if (abs(high_score - mouse_pos.y) < threshold.y) {
          ImGui::BeginTooltip();
          ImGui::TextFmt("High score: {}", MaybeIntToString(high_score, 2));
          ImGui::EndTooltip();

          float float_high_score = high_score;
          float mouse_x = mouse_pos.x;
          ImPlot::PlotScatter("HighScoreDot", &mouse_x, &float_high_score, 1, spec);
        } else if (score_target > 0 && abs(score_target - mouse_pos.y) < threshold.y) {
          ImGui::BeginTooltip();
          ImGui::TextFmt("Target score: {}", MaybeIntToString(score_target, 2));
          ImGui::EndTooltip();

          float mouse_x = mouse_pos.x;
          float float_score_target = score_target;
          ImPlot::PlotScatter("ScoreTargetDot", &mouse_x, &float_score_target, 1, spec);
        }
      }
    }
  }

  ImPlot::EndPlot();
}

}  // namespace aim
