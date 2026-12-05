#include "scenario_ui.h"

#include <optional>
#include <string>

#include "absl/algorithm/container.h"
#include "aim/common/imgui_ext.h"
#include "aim/common/mat_icons.h"
#include "aim/common/name_util.h"
#include "aim/common/times.h"
#include "aim/common/util.h"
#include "aim/core/application.h"
#include "aim/core/guide_manager.h"
#include "aim/core/playlist_manager.h"
#include "aim/core/scenario_manager.h"
#include "aim/core/stats_manager.h"
#include "aim/ui/editor/scenario_editor_common.h"
#include "aim/ui/editor/scenario_editor_screen.h"
#include "aim/ui/object_browser.h"
#include "aim/ui/scenario_context_menu.h"
#include "aim/ui/stats/stats_screen.h"
#include "imgui.h"

namespace aim {
namespace {

class ScenariosComponentImpl : public ScenariosComponent {
 public:
  void Show() override {
    scenario_menu_.DrawDialogs();

    ImGuiTableFlags flags = ImGuiTableFlags_BordersInnerV;
    if (ImGui::BeginTable("ScenarioColumns", 2, flags)) {
      ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, GetDefaultObjectBrowserWidth());
      ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch);

      ImGui::TableNextColumn();
      DrawScenarioBrowserPanel();

      ImGui::TableNextColumn();
      DrawCurrentScenarioPanel();

      ImGui::EndTable();
    }
  }

 private:
  void DrawScenarioBrowserPanel() {
    ImGui::IdGuard cid("ScenarioBrowser");
    ImGui::Spacing();
    if (ImGui::Button(std::format("{} Scenario", icons::kAdd))) {
      ScenarioEditorOptions opts;
      opts.scenario_name = "";
      opts.is_new_copy = true;
      app_.PushNextScreen(CreateScenarioEditorScreen(opts));
    }

    ImGui::SpacedSeparator();

    ObjectBrowser::Result result;
    browser_->Draw(&result);
    if (result.selected_object_name) {
      app_.scenario_manager().SetCurrentScenario(*result.selected_object_name);
    }
  }

  void DrawCurrentScenarioPanel() {
    ImGui::IdGuard cid("CurrentScenario");
    auto maybe_current_scenario = app_.scenario_manager().GetCurrentScenario();
    if (!maybe_current_scenario) {
      return;
    }
    const ScenarioItem& item = *maybe_current_scenario;
    std::optional<ScenarioDef> evaluated_def =
        app_.scenario_manager().GetEvaluatedScenarioDef(item.name);
    ImGui::Spacing();
    if (ImGui::Button(std::format("{}", icons::kPlayArrow))) {
      app_.state().scenario_run_option = ScenarioRunOption::START_CURRENT;
    }
    ImGui::SameLine();
    ImGui::Text(item.name);
    const NameInfo name_info = GetNameInfo(item.name);

    ScenarioContextMenuOptions menu_options;
    menu_options.show_remove_from_recents = true;

    const char* popup_id = "CurrentScenarioMenu";
    scenario_menu_.DrawForLastItem(popup_id, item.name, menu_options);
    ImGui::SameLine();
    if (ImGui::MenuButton()) {
      ImGui::OpenPopup(popup_id);
    }

    ImGui::SameLine();
    DrawStarButton(ObjectType::SCENARIO, item.name, app_);

    if (evaluated_def) {
      std::vector<std::string> chips;
      auto type_it = kScenarioTypeDisplayNameMap.find(evaluated_def->type_case());
      if (type_it != kScenarioTypeDisplayNameMap.end()) {
        chips.push_back(type_it->second);
      }

      auto shot_type_it = kShotTypeDisplayNameMap.find(evaluated_def->shot_type().type_case());
      if (shot_type_it != kShotTypeDisplayNameMap.end()) {
        chips.push_back(shot_type_it->second);
      }

      if (chips.size() > 0) {
        ImGui::SpacedSeparator();
        // TODO: Use better visual type other than disabled button.
        ImGui::BeginDisabled();
        ImGui::LoopId lid;
        for (int i = 0; i < chips.size(); ++i) {
          auto id = lid.Get();
          if (i > 0) {
            ImGui::SameLine();
          }
          ImGui::Button(chips[i]);
        }
        ImGui::EndDisabled();
      }

      if (evaluated_def->score_targets().target_score() > 0) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextFmt("Target score: {}",
                       MaybeIntToString(evaluated_def->score_targets().target_score(), 1));
      }

      ImGui::AlignTextToFramePadding();
      std::string l_string = MaybeIntToString(evaluated_def->level_overrides().level_offset(), 1);
      ImGui::TextFmt("Base level: {}", l_string);
      ImGui::SameLine();
      ImGui::HelpMarker(std::format("Scenario \"{}\" is equivalent to \"{} L{}\"",
                                    name_info.base_name,
                                    name_info.base_name,
                                    l_string));
    }

    auto stats = app_.stats_manager().GetAggregateStats(item.name);
    if (stats.total_runs > 0) {
      ImGui::IdGuard cid("HighScore");
      ImGui::SpacedSeparator();
      ImGui::AlignTextToFramePadding();
      ImGui::Text("High score");
      ImGui::SameLine();
      if (ImGui::Button(MaybeIntToString(stats.high_score_stats.score))) {
        app_.GetCurrentScreen()->PushNextScreen(
            CreateStatsScreen(item.name, stats.high_score_stats.stats_id, false));
      }
      ImGui::HelpTooltip("View stats for run.");
      std::string high_score_time = GetHowLongAgoStringFromEpochSeconds(
          stats.high_score_stats.epoch_seconds, GetNowEpochSeconds());
      ImGui::SameLine();
      ImGui::TextFmt("({})", high_score_time);

      std::string last_run_str = GetHowLongAgoStringFromEpochSeconds(
          stats.last_run_stats.epoch_seconds, GetNowEpochSeconds());
      ImGui::AlignTextToFramePadding();
      if (stats.total_runs == 1) {
        ImGui::TextFmt("1 run ({})", last_run_str);
      } else {
        ImGui::TextFmt("{} runs ({})", stats.total_runs, last_run_str);
      }
      ImGui::SameLine();
      if (ImGui::Button(icons::kQueryStats)) {
        app_.GetCurrentScreen()->PushNextScreen(
            CreateStatsScreen(item.name, app_.stats_manager().GetLatestRunId(item.name), false));
      }
      ImGui::HelpTooltip("View stats for all runs");
    }

    std::string description = FirstNonEmpty(item.unevaluated_def.description(),
                                            item.unevaluated_def.reference_def().description());
    if (description.size() > 0) {
      ImGui::SpacedSeparator();
      ImGui::TextWrapped(description);
    }

    if (cached_scenario_name_ != item.name) {
      // Calculate "expensive" things only the first time the scenario is switched to.
      matching_playlists_ = app_.playlist_manager().FindPlaylistsContainingScenario(item.name);
      absl::c_sort(*matching_playlists_);
      referencing_scenarios_ = app_.scenario_manager().GetReferencingScenarios(item.name);
      absl::c_sort(referencing_scenarios_);
      cached_scenario_name_ = item.name;
    }

    std::string referenced_scenario = item.unevaluated_def.reference_def().scenario_name();
    if (!referenced_scenario.empty()) {
      ImGui::SpacedSeparator();
      ImGui::IdGuard cid("ReferencedScenario");
      ImGui::AlignTextToFramePadding();
      ImGui::Text("Referenced scenario");
      ImGui::SameLine();
      ImGui::HelpMarker(
          "This scenario references/extends the following scenario. Editing the referenced "
          "scenario will alter the behavior of this scenario.");
      ImGui::SameLine();
      if (ImGui::Button(referenced_scenario)) {
        app_.scenario_manager().SetCurrentScenario(referenced_scenario);
      }
      scenario_menu_.DrawForLastItem("ReferencedScenarioMenu", referenced_scenario, menu_options);
    }

    if (!referencing_scenarios_.empty()) {
      ImGui::SpacedSeparator();
      ImGui::Text("Referencing scenarios");
      ImGui::SameLine();
      ImGui::HelpMarker(
          "Scenarios that extend this scenario. Changing this scenario would change the following "
          "ones too.");
      ImGui::Indent();
      ImGui::LoopId loop_id;
      for (const std::string& name : referencing_scenarios_) {
        auto lid = loop_id.Get();
        if (ImGui::Button(name)) {
          app_.scenario_manager().SetCurrentScenario(name);
        }
        scenario_menu_.DrawForLastItem("ReferencingScenarioMenu", name, menu_options);
      }
      ImGui::Unindent();
    }

    NameInfo base_name = GetNameInfo(item.name);
    {
      ImGui::IdGuard playlist_id("RelatedPlaylists");
      ImGui::SpacedSeparator();
      ImGui::Text("Related playlists");
      ImGui::Indent();
      auto related_playlist_button = [](const std::string& name, Application& app) {
        if (ImGui::Button(name)) {
          app.playlist_manager().SetCurrentPlaylist(name);
          app.state().go_to_app_screen = AppScreen::PLAYLISTS;
        }
      };

      NameInfo levels_name = base_name;
      levels_name.level = {};
      levels_name.is_level_variations = true;
      related_playlist_button(levels_name.GetFullName(), app_);

      NameInfo cm_name = base_name;
      cm_name.cm_per_360 = {};
      cm_name.is_cm360_variations = true;
      related_playlist_button(cm_name.GetFullName(), app_);

      if (!matching_playlists_->empty()) {
        for (const std::string& playlist_name : *matching_playlists_) {
          related_playlist_button(playlist_name, app_);
        }
      }
      ImGui::Unindent();
    }
     
    {
      ImGui::IdGuard playlist_id("RelatedGuides");
      ImGui::SpacedSeparator();
      ImGui::Text("Related guides");
      ImGui::Indent();
      auto related_guide_button = [](const std::string& name, Application& app) {
        if (ImGui::Button(name)) {
          app.guide_manager().SetCurrentGuide(name);
          app.state().go_to_app_screen = AppScreen::GUIDES;
        }
      };
      NameInfo guide_name = base_name;
      guide_name.level = {};
      guide_name.cm_per_360 = {};
      guide_name.is_level_variations = true;
      guide_name.is_cm360_variations = true;
      related_guide_button(guide_name.GetFullName(), app_);

      ImGui::Unindent();
    }

    {
      ImGui::IdGuard playlist_id("RelatedScenarios");
      ImGui::SpacedSeparator();
      ImGui::Text("Scenario variations");
      ImGui::Indent();
      auto related_scenario_button = [this](const std::string& name) {
        if (ImGui::Button(name)) {
          app_.scenario_manager().SetCurrentScenario(name);
        }
      };
      related_scenario_button(base_name.base_name);
      {
        NameInfo scenario_name;
        scenario_name.base_name = base_name.base_name;
        scenario_name.is_poke = true;
        related_scenario_button(scenario_name.GetFullName());
      }
      {
        NameInfo scenario_name;
        scenario_name.base_name = base_name.base_name;
        scenario_name.is_move = true;
        related_scenario_button(scenario_name.GetFullName());
      }
      {
        NameInfo scenario_name;
        scenario_name.base_name = base_name.base_name;
        scenario_name.radius_larger = 10;
        related_scenario_button(scenario_name.GetFullName());
      }
      {
        NameInfo scenario_name;
        scenario_name.base_name = base_name.base_name;
        scenario_name.radius_smaller = 10;
        related_scenario_button(scenario_name.GetFullName());
      }
      {
        NameInfo scenario_name;
        scenario_name.base_name = base_name.base_name;
        scenario_name.faster = 10;
        related_scenario_button(scenario_name.GetFullName());
      }
      {
        NameInfo scenario_name;
        scenario_name.base_name = base_name.base_name;
        scenario_name.slower = 10;
        related_scenario_button(scenario_name.GetFullName());
      }

      ImGui::Unindent();
    }

  }

  Application& app_ = GetUiApp();
  std::unique_ptr<ObjectBrowser> browser_ = CreateObjectBrowser(ObjectType::SCENARIO);

  // The scenario which cached information was stored for
  std::string cached_scenario_name_;
  std::optional<std::vector<std::string>> matching_playlists_;
  std::vector<std::string> referencing_scenarios_;

  ScenarioContextMenu scenario_menu_{"ScenariosContextMenu"};
};

}  // namespace

std::unique_ptr<ScenariosComponent> CreateScenariosComponent() {
  return std::make_unique<ScenariosComponentImpl>();
}

}  // namespace aim
