#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace aim {

// Helper passed to context-specific menu callbacks so custom sections only draw
// a leading separator when at least one item is actually rendered.
class ScenarioContextMenuSection {
 public:
  explicit ScenarioContextMenuSection(bool prepend_separator);

  bool Item(const std::string& label, const std::string& tooltip = "");
  bool BeginSubmenu(const char* label);

  bool has_drawn_items() const {
    return has_drawn_items_;
  }

 private:
  void DrawSeparatorIfNeeded();

  bool needs_separator_;
  bool has_drawn_items_ = false;
};

struct ScenarioContextMenuOptions {
  bool show_view_scenario = false;
  bool show_edit = true;
  bool show_copy = true;
  bool show_select_variation = true;
  bool show_clear_variation = true;
  bool show_remove_from_recents = false;
  bool show_add_to_playlist = true;
  bool show_advanced = true;
  bool show_delete = true;

  // Optional playlist name (full or base) to exclude from the "Add to playlist" submenu.
  std::string_view exclude_playlist_name;

  // Optional callbacks invoked only while the popup is open, allowing flows to add
  // context-specific items without duplicating the core scenario menu.
  std::function<void(ScenarioContextMenuSection&)> draw_extra_items;
  std::function<void(ScenarioContextMenuSection&)> draw_extra_advanced_items;
};

// Shared right-click / popup context menu for scenarios across UI screens.
// Owns modal dialogs triggered by menu actions (delete confirmation, select variation,
// create levels playlist). Call DrawDialogs() once per frame at a stable ImGui ID scope,
// and DrawForLastItem() for each scenario item.
class ScenarioContextMenu {
 public:
  struct DialogResult {
    std::optional<std::string> selected_variation;
    std::optional<std::string> deleted_scenario;
    std::optional<std::string> created_levels_playlist;
  };

  explicit ScenarioContextMenu(const std::string& id);
  ~ScenarioContextMenu();

  ScenarioContextMenu(const ScenarioContextMenu&) = delete;
  ScenarioContextMenu& operator=(const ScenarioContextMenu&) = delete;

  // Draws any active modal dialogs opened by this menu. Must be called once per frame
  // outside of item loops and context menus.
  // When auto_select_variation is true, confirming a variation automatically sets the
  // current scenario on ScenarioManager.
  DialogResult DrawDialogs(bool auto_select_variation = true);

  // Draws the context menu popup bound to the last ImGui item and registers right-click
  // opening for it. Can also be opened programmatically via ImGui::OpenPopup(popup_id).
  void DrawForLastItem(const char* popup_id,
                       const std::string& scenario_name,
                       const ScenarioContextMenuOptions& options = {});

  // Opens the select variation dialog for the given scenario.
  void OpenSelectVariationDialog(const std::string& scenario_name);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace aim
