#include "playlist_manager.h"

#include <algorithm>
#include <cassert>
#include <format>
#include <unordered_map>
#include <unordered_set>

#include "absl/container/flat_hash_map.h"
#include "absl/strings/strip.h"
#include "aim/common/collections.h"
#include "aim/common/name_util.h"
#include "aim/common/proto_util.h"
#include "aim/common/resource_name.h"
#include "aim/common/util.h"
#include "aim/core/scenario_manager.h"
#include "aim/core/settings_manager.h"

namespace aim {
namespace {

struct CopiedScenario {
  std::string old_name;
  std::string new_name;
  ScenarioDef def;
};

std::unordered_map<std::string, CopiedScenario> CopyPlaylistScenarios(
    const std::unordered_set<std::string>& scenarios_to_copy,
    const std::string& bundle_name,
    ScenarioManager* scenario_manager,
    CopyPlaylistOptions options) {
  std::unordered_map<std::string, CopiedScenario> copied_scenario_map;
  std::unordered_map<std::string, std::string> new_name_map;
  for (const std::string& raw_source_scenario_name : scenarios_to_copy) {
    std::string source_scenario_name = GetNameInfo(raw_source_scenario_name).base_name;
    if (source_scenario_name.empty() || copied_scenario_map.contains(source_scenario_name)) {
      continue;
    }
    auto source_scenario = scenario_manager->GetScenario(source_scenario_name);
    if (!source_scenario) {
      // Skip invalid scenarios.
      continue;
    }
    ResourceName new_scenario_name = ResourceName::Parse(source_scenario->name);
    *new_scenario_name.mutable_bundle_name() = bundle_name;

    std::string* relative_name = new_scenario_name.mutable_relative_name();
    if (options.remove_prefix.size() > 0) {
      *relative_name = absl::StripLeadingAsciiWhitespace(
          absl::StripPrefix(*relative_name, options.remove_prefix));
    }
    if (options.add_prefix.size() > 0) {
      *relative_name = std::format("{} {}", options.add_prefix, *relative_name);
    }

    CopiedScenario& copied_scenario = copied_scenario_map[source_scenario_name];
    copied_scenario.old_name = source_scenario_name;
    ScenarioDef& new_def = copied_scenario.def;
    if (options.as_references) {
      new_def.mutable_reference_def()->set_scenario_name(source_scenario_name);
    } else {
      new_def = source_scenario->unevaluated_def;
    }
    copied_scenario.new_name =
        scenario_manager->SaveScenarioWithUniqueName(new_scenario_name.full_name(), new_def);
    new_name_map[source_scenario_name] = copied_scenario.new_name;
  }
  if (!options.as_references) {
    // Make sure any copied scenarios which were references that pointed to other scenarios in
    // the playlist are updated to point to the version in the new playlist.
    for (auto& entry : copied_scenario_map) {
      ScenarioDef& def = entry.second.def;
      if (def.has_reference_def()) {
        NameInfo ref_info = GetNameInfo(def.reference_def().scenario_name());
        auto new_referenced_scenario = new_name_map.find(ref_info.base_name);
        if (new_referenced_scenario != new_name_map.end()) {
          ref_info.base_name = new_referenced_scenario->second;
          def.mutable_reference_def()->set_scenario_name(ref_info.GetFullName());
          scenario_manager->UpdateScenario(entry.second.new_name, def);
        }
      }
    }
  }
  return copied_scenario_map;
}

template <typename Fn>
std::optional<int> FindFirstProgressItem(const std::vector<PlaylistItemProgress>& progress_list,
                                         int current_index,
                                         Fn fn) {
  if (progress_list.empty()) {
    return {};
  }
  int i = current_index;
  if (!IsValidIndex(progress_list, i)) {
    i = 0;
  }
  for (int n = 0; n < progress_list.size(); ++n) {
    auto& item = progress_list[i];
    bool matches = fn(item);
    if (matches) {
      return i;
    }
    i = (i + 1) % progress_list.size();
  }
  return {};
}

std::optional<int> GetIncrementRunDoneIndex(PlaylistRun* run, const std::string& scenario_name) {
  auto& progress_list = run->progress_list;
  int current_index = run->current_index;

  std::optional<int> first_not_done =
      FindFirstProgressItem(progress_list, current_index, [&](const PlaylistItemProgress& item) {
        return !item.IsDone() && item.item.scenario() == scenario_name;
      });
  if (first_not_done) {
    return first_not_done;
  }
  // Now return the first of any matching the scenario.
  return FindFirstProgressItem(progress_list, current_index, [&](const PlaylistItemProgress& item) {
    return item.item.scenario() == scenario_name;
  });
}

bool RenameScenarioInPlaylistDef(PlaylistDef* def,
                                 const std::string& old_base_name,
                                 const std::string& new_base_name) {
  bool changed = false;
  for (auto& item : *def->mutable_items()) {
    NameInfo item_name_info = GetNameInfo(item.scenario());
    if (item_name_info.base_name == old_base_name) {
      changed = true;
      item_name_info.base_name = new_base_name;
      item.set_scenario(item_name_info.GetFullName());
    }
  }

  const std::string& level_scenario = def->levels().base_scenario();
  if (level_scenario.size() > 0) {
    NameInfo item_name_info = GetNameInfo(level_scenario);
    if (item_name_info.base_name == old_base_name) {
      changed = true;
      item_name_info.base_name = new_base_name;
      def->mutable_levels()->set_base_scenario(item_name_info.GetFullName());
    }
  }
  return changed;
}

class PlaylistManagerImpl : public PlaylistManager {
 public:
  explicit PlaylistManagerImpl() {
    playlist_names_ = std::make_shared<std::vector<std::string>>();
    playlist_guide_names_ = std::make_shared<std::vector<std::string>>();
  }

  void StartReload() override {
    playlist_map_.clear();
  }

  void LoadPlaylistsFromBundle(const std::string& bundle_name, const BundleFile& bundle) override {
    for (const BundlePlaylist& playlist : bundle.playlists()) {
      ResourceName name(bundle_name, playlist.name());
      std::string full_name = name.full_name();
      NameInfo info = GetNameInfo(full_name);
      if (!info.HasDynamicSuffix()) {
        auto& item = playlist_map_[full_name];
        item.name = full_name;
        *item.mutable_def() = playlist.def();
      }
    }
  }

  void FinishReload() override {
    UpdatePlaylistListFromMap();
    playlist_run_map_.clear();
  }

  void AddPlaylistsForBundle(const std::string& bundle_name, BundleFile* bundle_file) override {
    for (const std::string& full_name : *playlist_names_) {
      ResourceName name = ResourceName::Parse(full_name);
      if (name.bundle_name() == bundle_name) {
        BundlePlaylist& bundle_playlist = *bundle_file->add_playlists();
        bundle_playlist.set_name(name.relative_name());
        *bundle_playlist.mutable_def() = playlist_map_[full_name].def();
      }
    }
  }

  std::shared_ptr<PlaylistRun> GetCurrentRun() override {
    if (current_playlist_name_.size() == 0) {
      return nullptr;
    }
    return GetRun(current_playlist_name_);
  }

  const std::string& current_playlist_name() const override {
    return current_playlist_name_;
  }

  // Don't hold onto the pointer for long periods of time as it could be invalidated.
  std::shared_ptr<PlaylistRun> GetRun(const std::string& name) override {
    auto existing_run = GetOptionalExistingRun(name);
    if (existing_run != nullptr) {
      return existing_run;
    }
    auto playlist = GetPlaylist(name);
    if (playlist) {
      auto run = std::make_shared<PlaylistRun>();
      *run = InitializeRun(*playlist);
      playlist_run_map_[name] = run;
      return run;
    }

    return nullptr;
  }

  void ClearRun(const std::string& name) override {
    playlist_run_map_.erase(name);
  }

  void SetCurrentPlaylist(const std::string& name) override {
    current_playlist_name_ = name;
  }

  std::shared_ptr<std::vector<std::string>> playlist_names() const override {
    return playlist_names_;
  }

  std::shared_ptr<std::vector<std::string>> playlist_guide_names() const override {
    return playlist_guide_names_;
  }

  std::optional<Playlist> GetPlaylist(const std::string& playlist_name) const override {
    std::unordered_set<std::string> visited;
    return GetPlaylistInternal(playlist_name, 0, &visited);
  }

  std::optional<Playlist> GetPlaylistInternal(const std::string& playlist_name,
                                              int depth,
                                              std::unordered_set<std::string>* visited) const {
    auto it = playlist_map_.find(playlist_name);
    if (it != playlist_map_.end()) {
      return it->second;
    }
    if (depth > 300 || visited->contains(playlist_name)) {
      return {};
    }
    visited->insert(playlist_name);
    NameInfo name_info = GetNameInfo(playlist_name);

    if (name_info.is_cm360_variations && name_info.is_level_variations) {
      // Cannot be both Levels and cm360 for a playlist.
      return {};
    }

    if (name_info.is_cm360_variations) {
      NameInfo stripped_name_info;
      stripped_name_info.base_name = name_info.base_name;
      stripped_name_info.is_level_variations = false;
      stripped_name_info.is_cm360_variations = false;

      // TODO: confirm it is a real scenario name?
      Playlist playlist;
      playlist.name = playlist_name;
      playlist.playlist_name_info = name_info;
      auto* d = playlist.mutable_def();
      auto add_item = [&](float cm) {
        auto* item = d->add_items();
        stripped_name_info.cm_per_360 = cm;
        item->set_scenario(stripped_name_info.GetFullName());
        item->set_num_plays(1);
      };
      Settings settings;
      if (settings_manager_ != nullptr) {
        settings = settings_manager_->GetCurrentSettings();
      }
      if (settings.default_cm_per_360s_size() > 0) {
        for (float cm : settings.default_cm_per_360s()) {
          add_item(cm);
        }
      } else {
        for (int cm : kDefaultCm360s) {
          add_item(cm);
        }
      }
      return playlist;
    }
    if (name_info.is_level_variations) {
      NameInfo stripped_name_info;
      stripped_name_info.base_name = name_info.base_name;
      stripped_name_info.is_level_variations = false;
      stripped_name_info.is_cm360_variations = false;

      // TODO: confirm it is a real scenario name?
      Playlist playlist;
      playlist.name = playlist_name;
      playlist.playlist_name_info = name_info;
      auto* l = playlist.mutable_def()->mutable_levels();
      l->set_base_scenario(stripped_name_info.GetFullName());
      l->set_min_level(1);
      l->set_max_level(40);
      return playlist;
    }

    if (name_info.HasDynamicSuffix()) {
      auto playlist = GetPlaylistInternal(name_info.base_name, depth + 1, visited);
      if (playlist) {
        playlist->name = playlist_name;
        playlist->playlist_name_info = name_info;
        return playlist;
      }
    }

    return {};
  }

  void AddScenarioToPlaylist(const std::string& playlist_name,
                             const std::string& scenario_name) override {
    // Make sure we add the scenarios to the base playlist.
    NameInfo name_info = GetNameInfo(playlist_name);
    auto it = playlist_map_.find(name_info.base_name);
    if (it == playlist_map_.end()) {
      return;
    }
    Playlist& playlist = it->second;
    if (playlist.def().has_levels()) {
      // Can't add scenarios to levels playlist
      return;
    }
    // TODO: Handle benchmark type
    auto* item = playlist.mutable_def()->add_items();
    item->set_scenario(scenario_name);
    item->set_num_plays(1);
    dirty_bundles_.insert(GetBundleName(playlist.name));
    UpdatePlaylistRun(playlist.name, playlist.def());
  }

  void UpdatePlaylist(const std::string& name, const PlaylistDef& raw_def) override {
    NameInfo info = GetNameInfo(name);
    if (info.HasDynamicSuffix()) {
      assert(false && "Trying to update playlist with dynamic suffix");
      return;
    }

    // Normalize all dynamic names getting stored.
    PlaylistDef def = raw_def;
    if (!def.levels().base_scenario().empty()) {
      NormalizeName(def.mutable_levels()->mutable_base_scenario());
    }
    for (int i = 0; i < def.items_size(); ++i) {
      PlaylistItem* item = def.mutable_items(i);
      if (!item->scenario().empty()) {
        NormalizeName(item->mutable_scenario());
      }
    }

    auto& p = playlist_map_[name];
    p.name = name;
    *p.mutable_def() = def;
    UpdatePlaylistListFromMap();
    UpdatePlaylistRun(p.name, def);
    dirty_bundles_.insert(GetBundleName(name));
  }

  bool DeletePlaylist(const std::string& name) override {
    playlist_map_.erase(name);
    playlist_run_map_.erase(name);
    UpdatePlaylistListFromMap();
    dirty_bundles_.insert(GetBundleName(name));
    return true;
  }

  bool RenamePlaylist(const std::string& old_name, const std::string& new_name) override {
    NameInfo old_info = GetNameInfo(old_name);
    NameInfo new_info = GetNameInfo(new_name);
    if (old_info.HasDynamicSuffix() || new_info.HasDynamicSuffix()) {
      assert(false && "Trying to rename playlist with dynamic suffix");
      return false;
    }

    if (old_name == new_name || playlist_map_.contains(new_name)) {
      return false;
    }
    auto it = playlist_map_.find(old_name);
    if (it == playlist_map_.end()) {
      return false;
    }
    if (current_playlist_name_ == old_name) {
      current_playlist_name_ = new_name;
    }
    if (playlist_run_map_.contains(old_name)) {
      auto run = playlist_run_map_[old_name];
      run->playlist.name = new_name;
      playlist_run_map_[new_name] = run;
      playlist_run_map_.erase(old_name);
    }
    PlaylistDef moved_def = std::move(*it->second.mutable_def());
    playlist_map_.erase(it);
    auto& new_playlist = playlist_map_[new_name];
    new_playlist.name = new_name;
    *new_playlist.mutable_def() = std::move(moved_def);
    dirty_bundles_.insert(GetBundleName(old_name));
    dirty_bundles_.insert(GetBundleName(new_name));
    UpdatePlaylistListFromMap();

    for (auto& listener : rename_listeners_) {
      listener(old_name, new_name);
    }
    return true;
  }

  void RenameScenarioInAllPlaylists(const std::string& old_name,
                                    const std::string& new_name) override {
    std::string old_base_name = GetNameInfo(old_name).base_name;
    std::string new_base_name = GetNameInfo(new_name).base_name;
    if (old_base_name.empty() || old_base_name == new_base_name) {
      return;
    }

    for (auto& entry : playlist_map_) {
      PlaylistDef* def = entry.second.mutable_def();
      if (RenameScenarioInPlaylistDef(def, old_base_name, new_base_name)) {
        UpdatePlaylistRun(entry.second.name, *def);
        dirty_bundles_.insert(GetBundleName(entry.second.name));
      }
    }

    // Update current playlist if it is a dynamic playlist (Levels or cm360) for this scenario.
    NameInfo current_info = GetNameInfo(current_playlist_name_);
    if (current_info.base_name == old_base_name &&
        (current_info.is_level_variations || current_info.is_cm360_variations)) {
      current_info.base_name = new_base_name;
      current_playlist_name_ = current_info.GetFullName();
    }

    // Invalidate any current runs.
    std::vector<std::string> dynamic_runs_to_clear;
    for (const auto& entry : playlist_run_map_) {
      NameInfo run_info = GetNameInfo(entry.first);
      if (run_info.base_name == old_base_name &&
          (run_info.is_level_variations || run_info.is_cm360_variations)) {
        dynamic_runs_to_clear.emplace_back(entry.first);
      }
    }
    for (auto& name : dynamic_runs_to_clear) {
      playlist_run_map_.erase(name);
    }
  }

  std::vector<std::string> FindPlaylistsContainingScenario(
      const std::string& scenario_name) const override {
    std::string base_name = GetNameInfo(scenario_name).base_name;
    std::vector<std::string> matching_playlists;
    for (const auto& entry : playlist_map_) {
      const Playlist& playlist = entry.second;
      bool is_match = false;
      for (const auto& item : playlist.def().items()) {
        if (GetNameInfo(item.scenario()).base_name == base_name) {
          is_match = true;
        }
      }

      if (!playlist.def().levels().base_scenario().empty()) {
        if (GetNameInfo(playlist.def().levels().base_scenario()).base_name == base_name) {
          is_match = true;
        }
      }

      if (is_match) {
        matching_playlists.push_back(playlist.name);
      }
    }
    return matching_playlists;
  }

  std::vector<std::string> GetAllRelativeNamesInBundle(const std::string& bundle_name) override {
    std::vector<std::string> names;
    for (const std::string& playlist_name : *playlist_names_) {
      ResourceName name = ResourceName::Parse(playlist_name);
      if (name.bundle_name() == bundle_name) {
        names.push_back(name.relative_name());
      }
    }
    return names;
  }

  std::optional<std::string> CopyPlaylist(const std::string& source_playlist_full_name,
                                          const std::string& new_playlist_full_name,
                                          CopyPlaylistOptions options) override {
    if (scenario_manager_ == nullptr) {
      assert(false && "ScenarioManager not initialized");
      return {};
    }
    auto source_playlist = GetPlaylist(source_playlist_full_name);
    if (!source_playlist) {
      return {};
    }

    // Copy all scenarios if necessary.
    ResourceName new_playlist_name = ResourceName::Parse(new_playlist_full_name);
    auto taken_names = GetAllRelativeNamesInBundle(new_playlist_name.bundle_name());
    *new_playlist_name.mutable_relative_name() =
        MakeUniqueName(new_playlist_name.relative_name(), taken_names);

    PlaylistDef dest = source_playlist->def();
    bool is_levels = dest.has_levels();
    if (!is_levels) {
      // Bake dynamic suffixes.
      dest.clear_items();
      auto items = source_playlist->items(scenario_manager_);
      dest.mutable_items()->Add(items.begin(), items.end());
    }

    if (options.deep_copy) {
      std::unordered_set<std::string> scenarios_to_copy;
      if (is_levels) {
        scenarios_to_copy.insert(GetNameInfo(dest.levels().base_scenario()).base_name);
      } else {
        for (const auto& source_item : source_playlist->items(scenario_manager_)) {
          scenarios_to_copy.insert(GetNameInfo(source_item.scenario()).base_name);
        }
      }
      std::unordered_map<std::string, CopiedScenario> copied_scenario_map = CopyPlaylistScenarios(
          scenarios_to_copy, new_playlist_name.bundle_name(), scenario_manager_, options);

      dest.clear_items();
      if (is_levels) {
        NameInfo base_info = GetNameInfo(dest.levels().base_scenario());
        auto it = copied_scenario_map.find(base_info.base_name);
        if (it != copied_scenario_map.end()) {
          base_info.base_name = it->second.new_name;
          dest.mutable_levels()->set_base_scenario(base_info.GetFullName());
        }
      } else {
        for (const auto& source_item : source_playlist->items(scenario_manager_)) {
          NameInfo item_name_info = GetNameInfo(source_item.scenario());
          auto it = copied_scenario_map.find(item_name_info.base_name);
          if (it != copied_scenario_map.end()) {
            const CopiedScenario& copied_scenario = it->second;
            PlaylistItem item = source_item;
            item_name_info.base_name = copied_scenario.new_name;
            item.set_scenario(item_name_info.GetFullName());
            *dest.add_items() = item;
          }
        }
      }
    }

    UpdatePlaylist(new_playlist_name.full_name(), dest);
    return new_playlist_name.full_name();
  }

  std::unordered_set<std::string> GetDirtyBundles() override {
    return dirty_bundles_;
  }

  void ClearDirtyBundles() override {
    dirty_bundles_.clear();
  }

  void RegisterRenameListener(std::function<void(const std::string& old_name,
                                                 const std::string& new_name)> listener) override {
    rename_listeners_.push_back(std::move(listener));
  }

  void RegisterDependencies(SettingsManager* settings_manager,
                            ScenarioManager* scenario_manager) override {
    settings_manager_ = settings_manager;
    scenario_manager_ = scenario_manager;
  }

 private:
  std::shared_ptr<PlaylistRun> GetOptionalExistingRun(const std::string& name) {
    auto it = playlist_run_map_.find(name);
    if (it != playlist_run_map_.end()) {
      return it->second;
    }
    return nullptr;
  }

  PlaylistRun InitializeRun(const Playlist& playlist) {
    PlaylistRun run;
    run.playlist = playlist;
    auto items = playlist.items(scenario_manager_);
    for (int i = 0; i < items.size(); ++i) {
      PlaylistItemProgress progress;
      progress.item = items[i];
      run.progress_list.push_back(progress);
    }
    return run;
  }

  void UpdatePlaylistListFromMap() {
    {
      auto new_playlist_names = std::make_shared<std::vector<std::string>>();
      new_playlist_names->reserve(playlist_map_.size());
      for (auto& entry : playlist_map_) {
        new_playlist_names->push_back(entry.second.name);
      }
      std::sort(new_playlist_names->begin(),
                new_playlist_names->end(),
                [](const std::string& lhs, const std::string& rhs) { return lhs < rhs; });

      playlist_names_ = new_playlist_names;
    }

    {
      // Add the default guides that exist for every playlist.
      auto new_names = std::make_shared<std::vector<std::string>>();
      new_names->reserve(playlist_names_->size());

      for (const std::string& playlist_name : *playlist_names_) {
        new_names->push_back(std::format("{} cm360", playlist_name));
      }
      playlist_guide_names_ = new_names;
    }
  }

  void UpdatePlaylistRun(const std::string& playlist_name, const PlaylistDef& new_def) {
    for (auto& entry : playlist_run_map_) {
      const std::string& run_name = entry.first;
      if (!run_name.starts_with(playlist_name)) {
        continue;
      }
      NameInfo run_name_info = GetNameInfo(run_name);
      if (run_name_info.base_name != playlist_name || run_name_info.is_level_variations ||
          run_name_info.is_cm360_variations) {
        continue;
      }
      std::shared_ptr<PlaylistRun> run = entry.second;
      if (IsEquivalentProto(new_def, run->playlist.def())) {
        continue;
      }

      // run->playlist.name = playlist_name;
      std::unordered_map<std::string, std::vector<PlaylistItemProgress>> scenario_progress_map;
      for (auto& progress : run->progress_list) {
        scenario_progress_map[progress.item.scenario()].push_back(progress);
      }

      *run->playlist.mutable_def() = new_def;
      run->progress_list.clear();

      auto items = run->playlist.items(scenario_manager_);
      for (int i = 0; i < items.size(); ++i) {
        auto& item = items[i];
        PlaylistItemProgress progress;
        progress.item = item;

        auto existing_progress_list = scenario_progress_map.find(item.scenario());
        if (existing_progress_list != scenario_progress_map.end()) {
          std::vector<PlaylistItemProgress>& progress_list = existing_progress_list->second;
          if (progress_list.size() > 0) {
            progress.runs_done = progress_list.front().runs_done;
            progress_list.erase(progress_list.begin());
          }
        }
        run->progress_list.push_back(progress);
      }
    }
  }

  std::string current_playlist_name_;
  std::shared_ptr<std::vector<std::string>> playlist_names_;
  std::shared_ptr<std::vector<std::string>> playlist_guide_names_;
  absl::flat_hash_map<std::string, Playlist> playlist_map_;
  std::unordered_map<std::string, std::shared_ptr<PlaylistRun>> playlist_run_map_;
  std::unordered_set<std::string> dirty_bundles_;
  std::vector<std::function<void(const std::string& old_name, const std::string& new_name)>>
      rename_listeners_;
  SettingsManager* settings_manager_ = nullptr;
  ScenarioManager* scenario_manager_ = nullptr;
};

std::vector<PlaylistItem> GetPlaylistItemsNoSuffix(const PlaylistDef& def) {
  std::vector<PlaylistItem> items;

  if (def.has_levels()) {
    if (def.levels().base_scenario().empty()) {
      return items;
    }
    NameInfo base_name = GetNameInfo(def.levels().base_scenario());
    items.reserve(50);
    float current_level = 1.0;
    if (def.levels().has_min_level()) {
      current_level = def.levels().min_level();
    }
    float step = 1;
    if (def.levels().level_step() > 0) {
      step = def.levels().level_step();
    }
    while (true) {
      if (current_level > def.levels().max_level() || items.size() > 200) {
        return items;
      }

      NameInfo level_info = base_name;
      level_info.level = current_level;

      items.emplace_back();
      auto& item = items.back();

      item.set_num_plays(FirstNonZero(def.levels().num_plays_per_level(), 1));
      item.set_scenario(level_info.GetFullName());

      current_level += step;
    }
  }

  items.reserve(def.items_size());
  for (const PlaylistItem& item : def.items()) {
    items.push_back(item);
  }

  return items;
}

}  // namespace

std::vector<PlaylistItem> Playlist::items(ScenarioManager* scenario_manager) const {
  auto item_list = GetPlaylistItemsNoSuffix(def_);
  for (auto& item : item_list) {
    if (playlist_name_info.HasDynamicSuffix()) {
      NameInfo scenario_name_info = GetNameInfo(item.scenario());
      if (!scenario_name_info.level && playlist_name_info.level && scenario_manager != nullptr) {
        // Scenario does not have explicit level. Increment off the base level for the scenario.
        auto scenario = scenario_manager->GetEvaluatedScenarioDef(item.scenario());
        if (scenario) {
          float level_offset = scenario->level_overrides().level_offset();
          if (level_offset != 0) {
            scenario_name_info.level = level_offset;
          }
        }
      }
      scenario_name_info.MergeDynamicSuffixes(playlist_name_info);
      scenario_name_info.is_cm360_variations = false;
      scenario_name_info.is_level_variations = false;
      item.set_scenario(scenario_name_info.GetFullName());
    }
  }
  return item_list;
}

std::unique_ptr<PlaylistManager> CreatePlaylistManager() {
  return std::make_unique<PlaylistManagerImpl>();
}

void PlaylistRun::Shuffle(Random& rand) {
  std::shuffle(progress_list.begin(), progress_list.end(), *rand.random_generator());
}

void PlaylistRun::IncrementRunDone(const std::string& scenario_name) {
  std::optional<int> index = GetIncrementRunDoneIndex(this, scenario_name);
  if (index) {
    auto& item = progress_list[*index];
    item.runs_done++;
    current_index = *index;
  }
}

std::optional<float> PlaylistRun::GetTargetScoreOverride(const std::string& scenario_name) {
  if (!playlist.def().has_levels()) {
    return {};
  }
  float target_score = playlist.def().levels().target_score();
  if (target_score <= 0) {
    return {};
  }

  if (progress_list.empty()) {
    return {};
  }

  NameInfo info = GetNameInfo(scenario_name);
  info.level = {};

  NameInfo base_info = GetNameInfo(progress_list[0].item.scenario());
  base_info.level = {};

  if (info.GetFullName() != base_info.GetFullName()) {
    return {};
  }

  return target_score;
}

std::optional<std::string> PlaylistRun::Next() {
  auto next_index = NextIndex();
  if (next_index) {
    current_index = *next_index;
    auto& item = progress_list[current_index];
    return item.item.scenario();
  }
  return {};
}

std::optional<int> PlaylistRun::NextIndex() {
  if (progress_list.empty()) {
    return {};
  }
  std::optional<int> first_not_done =
      FindFirstProgressItem(progress_list, current_index, [&](const PlaylistItemProgress& item) {
        return !item.IsDone();
      });
  if (first_not_done) {
    return first_not_done;
  }
  if (IsValidIndex(progress_list, current_index)) {
    return current_index;
  }
  int last_index = progress_list.size() - 1;
  return last_index;
}

float GetTargetScore(const std::string& scenario_name,
                     ScenarioDef scenario,
                     std::shared_ptr<PlaylistRun> run) {
  float target_score = scenario.score_targets().target_score();
  if (run) {
    auto target_score_override = run->GetTargetScoreOverride(scenario_name);
    if (target_score_override) {
      target_score = *target_score_override;
    }
  }
  return target_score;
}

}  // namespace aim
