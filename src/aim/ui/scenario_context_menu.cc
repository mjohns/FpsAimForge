#include "scenario_context_menu.h"

#include <format>
#include <unordered_set>
#include <vector>

#include "aim/common/collections.h"
#include "aim/common/imgui_ext.h"
#include "aim/common/mat_icons.h"
#include "aim/common/name_util.h"
#include "aim/common/resource_name.h"
#include "aim/core/application.h"
#include "aim/core/bundle_manager.h"
#include "aim/core/history_manager.h"
#include "aim/core/playlist_manager.h"
#include "aim/core/scenario_manager.h"
#include "aim/core/stats_manager.h"
#include "aim/ui/editor/scenario_editor_screen.h"
#include "aim/ui/select_variation_dialog.h"
#include "aim/ui/stats/stats_screen.h"
#include "aim/ui/ui_app.h"
#include "imgui.h"

namespace aim {
namespace {

constexpr int kMaxRecentPlaylistsInMenu = 6;

class CreateLevelsPlaylistDialog {
 public:
  explicit CreateLevelsPlaylistDialog(const std::string& id) : popup_(id) {}

  void NotifyOpen(const std::string& scenario_name, Application& app) {
    scenario_name_ = GetNameInfo(scenario_name).base_name;
    bundle_names_ = app.bundle_manager().GetWritableBundleNames();
    name_ = ResourceName::Parse(scenario_name_);
    if (app.bundle_manager().IsBundleReadonly(name_.bundle_name())) {
      *name_.mutable_bundle_name() = kUserBundleName;
    }
    popup_.Open();
  }

  std::optional<std::string> Draw(Application& app) {
    ImGui::IdGuard cid("CreateLevelsPlaylistDialogContent");
    std::optional<std::string> created_name;
    if (popup_.BeginModal()) {
      ImGui::SimpleDropdown(
          "BundlePicker", name_.mutable_bundle_name(), bundle_names_, ImGui::GetFrameHeight() * 9);
      ImGui::SameLine();
      ImGui::InputText("##RelativeNameInput", name_.mutable_relative_name());

      ImGui::Spacing();
      if (ImGui::Button("Create playlist")) {
        auto taken_names = app.playlist_manager().GetAllRelativeNamesInBundle(name_.bundle_name());
        *name_.mutable_relative_name() = MakeUniqueName(name_.relative_name(), taken_names);
        PlaylistDef def;
        auto* levels = def.mutable_levels();
        levels->set_base_scenario(scenario_name_);
        levels->set_max_level(40);
        app.playlist_manager().UpdatePlaylist(name_.full_name(), def);
        bool saved = app.bundle_manager().SaveDirtyBundles();
        if (saved) {
          app.playlist_manager().SetCurrentPlaylist(name_.full_name());
          app.history_manager().UpdateRecentView(ObjectType::PLAYLIST, name_.full_name());
          app.state().go_to_app_screen = AppScreen::PLAYLISTS;
          app.ReturnToHomeScreen();
          created_name = name_.full_name();
        }
        // TODO: Error popup if failed to save.
        popup_.Close();
      }
      ImGui::SameLine();
      if (ImGui::Button("Cancel")) {
        popup_.Close();
      }
      popup_.End();
    }
    return created_name;
  }

 private:
  ImGui::Popup popup_;
  std::string scenario_name_;
  ResourceName name_;
  std::vector<std::string> bundle_names_;
};

}  // namespace

ScenarioContextMenuSection::ScenarioContextMenuSection(bool prepend_separator)
    : needs_separator_(prepend_separator) {}

void ScenarioContextMenuSection::DrawSeparatorIfNeeded() {
  if (needs_separator_) {
    ImGui::SpacedSeparator();
    needs_separator_ = false;
  }
  has_drawn_items_ = true;
}

bool ScenarioContextMenuSection::Item(const std::string& label, const std::string& tooltip) {
  DrawSeparatorIfNeeded();
  bool clicked = ImGui::Selectable(label);
  if (!tooltip.empty()) {
    ImGui::HelpTooltip(tooltip);
  }
  return clicked;
}

bool ScenarioContextMenuSection::BeginSubmenu(const char* label) {
  DrawSeparatorIfNeeded();
  return ImGui::BeginMenu(label);
}

struct ScenarioContextMenu::Impl {
  explicit Impl(const std::string& id)
      : id(id),
        delete_confirmation_dialog(id + "_DeleteConfirmation"),
        create_levels_playlist_dialog(id + "_CreateLevelsPlaylist"),
        select_variation_dialog(id + "_SelectVariation", ObjectType::SCENARIO) {}

  void DrawAddToPlaylistMenu(const std::string& scenario_name,
                             std::string_view exclude_playlist_name) {
    ImGui::LoopId playlist_loop_id;
    std::string selected_playlist;
    std::string exclude_base_name = exclude_playlist_name.empty()
                                        ? ""
                                        : GetNameInfo(std::string(exclude_playlist_name)).base_name;
    auto recent_playlists = app.history_manager().GetCachedRecentNames(ObjectType::PLAYLIST);
    std::unordered_set<std::string> seen_base_names;
    int playlist_count = 0;
    for (const std::string& playlist_name : *recent_playlists) {
      if (playlist_count >= kMaxRecentPlaylistsInMenu) {
        break;
      }
      NameInfo playlist_info = GetNameInfo(playlist_name);
      if (playlist_info.IsUnderlyingItemReadonly() ||
          app.bundle_manager().IsBundleReadonly(GetBundleName(playlist_name))) {
        continue;
      }
      if (!exclude_base_name.empty() && playlist_info.base_name == exclude_base_name) {
        continue;
      }
      if (!seen_base_names.insert(playlist_info.base_name).second) {
        continue;
      }
      auto maybe_playlist = app.playlist_manager().GetPlaylist(playlist_info.base_name);
      if (!maybe_playlist.has_value() || maybe_playlist->def().has_levels()) {
        continue;
      }
      auto loop_guard = playlist_loop_id.Get("AddToPlaylist");
      playlist_count++;
      if (ImGui::MenuItem(playlist_info.base_name.c_str())) {
        selected_playlist = playlist_info.base_name;
      }
    }
    if (playlist_count == 0) {
      ImGui::BeginDisabled();
      ImGui::Text("No recent writable playlists");
      ImGui::EndDisabled();
    }
    if (!selected_playlist.empty()) {
      app.playlist_manager().AddScenarioToPlaylist(selected_playlist, scenario_name);
      app.bundle_manager().SaveDirtyBundles();
    }
  }

  void DrawAdvancedMenu(const std::string& scenario_name,
                        const ScenarioContextMenuOptions& options) {
    if (ImGui::Selectable("View stats")) {
      app.PushNextScreen(CreateStatsScreen(
          scenario_name, app.stats_manager().GetLatestRunId(scenario_name), false));
    }
    if (ImGui::Selectable("Copy as reference")) {
      ScenarioEditorOptions opts;
      opts.scenario_name = scenario_name;
      opts.is_new_copy = true;
      opts.copy_as_reference = true;
      app.PushNextScreen(CreateScenarioEditorScreen(opts));
    }
    if (ImGui::Selectable("Create levels playlist")) {
      create_levels_playlist_dialog.NotifyOpen(scenario_name, app);
    }
    if (options.draw_extra_advanced_items) {
      ScenarioContextMenuSection extra_section(/*prepend_separator=*/true);
      options.draw_extra_advanced_items(extra_section);
    }
  }

  void DrawMenuContents(const std::string& scenario_name,
                        const ScenarioContextMenuOptions& options) {
    NameInfo name_info = GetNameInfo(scenario_name);
    bool is_readonly = app.bundle_manager().IsBundleReadonly(GetBundleName(scenario_name));
    bool has_items_above = false;

    if (options.show_view_scenario) {
      has_items_above = true;
      if (ImGui::Selectable(std::format("{} View scenario", icons::kSearch))) {
        app.scenario_manager().SetCurrentScenario(scenario_name);
        app.state().go_to_app_screen = AppScreen::SCENARIOS;
        app.ReturnToHomeScreen();
      }
    }

    if (options.show_edit && !is_readonly) {
      has_items_above = true;
      if (ImGui::Selectable(std::format("{} Edit scenario", icons::kEdit))) {
        ScenarioEditorOptions opts;
        opts.scenario_name = scenario_name;
        app.PushNextScreen(CreateScenarioEditorScreen(opts));
      }
    }

    if (options.show_copy) {
      has_items_above = true;
      if (ImGui::Selectable(std::format("{} Copy scenario", icons::kContentCopy))) {
        ScenarioEditorOptions opts;
        opts.scenario_name = scenario_name;
        opts.is_new_copy = true;
        app.PushNextScreen(CreateScenarioEditorScreen(opts));
      }
    }

    if (options.show_select_variation) {
      has_items_above = true;
      if (ImGui::Selectable(std::format("{} Select variation", icons::kTune))) {
        select_variation_dialog.NotifyOpen(scenario_name);
      }
    }

    if (options.show_clear_variation && name_info.HasDynamicSuffix()) {
      has_items_above = true;
      if (ImGui::Selectable(std::format("{} Clear variation", icons::kClear))) {
        NameInfo clear_name = name_info;
        clear_name.ClearVariations();
        std::string new_name = clear_name.GetFullName();
        app.scenario_manager().SetCurrentScenario(new_name);
        app.history_manager().UpdateRecentView(ObjectType::SCENARIO, new_name);
      }
    }

    if (options.show_remove_from_recents) {
      auto recents = app.history_manager().GetCachedRecentNames(ObjectType::SCENARIO);
      if (VectorContains(*recents, scenario_name)) {
        has_items_above = true;
        if (ImGui::Selectable(std::format("{} Remove from recents", icons::kClose))) {
          app.history_manager().DeleteRecentView(ObjectType::SCENARIO, scenario_name);
        }
      }
    }

    if (options.draw_extra_items) {
      ScenarioContextMenuSection extra_section(/*prepend_separator=*/has_items_above);
      options.draw_extra_items(extra_section);
      if (extra_section.has_drawn_items()) {
        has_items_above = true;
      }
    }

    if (options.show_add_to_playlist || options.show_advanced) {
      if (has_items_above) {
        ImGui::SpacedSeparator();
      }
      has_items_above = true;
    }

    if (options.show_add_to_playlist && ImGui::BeginMenu("Add to playlist")) {
      DrawAddToPlaylistMenu(scenario_name, options.exclude_playlist_name);
      ImGui::EndMenu();
    }

    if (options.show_advanced && ImGui::BeginMenu("Advanced")) {
      DrawAdvancedMenu(scenario_name, options);
      ImGui::EndMenu();
    }

    if (options.show_delete && !is_readonly && !name_info.HasDynamicSuffix()) {
      if (has_items_above) {
        ImGui::SpacedSeparator();
      }
      if (ImGui::Selectable(std::format("{} Delete scenario", icons::kDelete))) {
        delete_confirmation_dialog.NotifyOpen(std::format("Delete \"{}\"?", scenario_name),
                                              scenario_name);
      }
    }
  }

  std::string id;
  Application& app = GetUiApp();
  ImGui::ConfirmationDialog<std::string> delete_confirmation_dialog;
  CreateLevelsPlaylistDialog create_levels_playlist_dialog;
  SelectVariationDialog select_variation_dialog;
};

ScenarioContextMenu::ScenarioContextMenu(const std::string& id)
    : impl_(std::make_unique<Impl>(id)) {}

ScenarioContextMenu::~ScenarioContextMenu() = default;

ScenarioContextMenu::DialogResult ScenarioContextMenu::DrawDialogs(bool auto_select_variation) {
  ImGui::IdGuard cid(impl_->id);
  DialogResult result;

  std::optional<std::string> scenario_to_delete = impl_->delete_confirmation_dialog.Draw("Delete");
  if (scenario_to_delete) {
    auto maybe_scenario = impl_->app.scenario_manager().GetScenario(*scenario_to_delete);
    if (maybe_scenario.has_value()) {
      impl_->app.scenario_manager().DeleteScenario(maybe_scenario->name);
      impl_->app.bundle_manager().SaveDirtyBundles();
      result.deleted_scenario = maybe_scenario->name;
    }
  }

  result.created_levels_playlist = impl_->create_levels_playlist_dialog.Draw(impl_->app);

  std::string updated_variation;
  if (impl_->select_variation_dialog.Draw(&updated_variation)) {
    result.selected_variation = updated_variation;
    if (auto_select_variation) {
      impl_->app.scenario_manager().SetCurrentScenario(updated_variation);
    }
  }

  return result;
}

void ScenarioContextMenu::DrawForLastItem(const char* popup_id,
                                          const std::string& scenario_name,
                                          const ScenarioContextMenuOptions& options) {
  if (ImGui::BeginPopupContextItem(popup_id)) {
    impl_->DrawMenuContents(scenario_name, options);
    ImGui::EndPopup();
  }
  ImGui::OpenPopupOnItemClick(popup_id, ImGuiPopupFlags_MouseButtonRight);
}

void ScenarioContextMenu::OpenSelectVariationDialog(const std::string& scenario_name) {
  impl_->select_variation_dialog.NotifyOpen(scenario_name);
}

}  // namespace aim
