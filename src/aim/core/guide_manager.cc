#include "guide_manager.h"

#include <algorithm>
#include <cassert>
#include <unordered_set>

#include "absl/container/flat_hash_map.h"
#include "aim/common/name_util.h"
#include "aim/common/resource_name.h"
#include "aim/core/settings_manager.h"

namespace aim {
namespace {

class GuideManagerImpl : public GuideManager {
 public:
  explicit GuideManagerImpl() {
    guide_names_ = std::make_shared<std::vector<std::string>>();
    guides_ = std::make_shared<std::vector<GuideItem>>();
  }

  void StartReload() override {
    guide_map_.clear();
  }

  void LoadGuidesFromBundle(const std::string& bundle_name, const BundleFile& bundle) override {
    for (const BundleGuide& guide : bundle.guides()) {
      ResourceName name(bundle_name, guide.name());
      std::string full_name = name.full_name();
      auto& item = guide_map_[full_name];
      item.name = full_name;
      item.def = guide.def();
    }
  }

  void FinishReload() override {
    UpdateGuideListFromMap();
  }

  void AddGuidesForBundle(const std::string& bundle_name, BundleFile* bundle_file) override {
    for (const std::string& full_name : *guide_names_) {
      ResourceName name = ResourceName::Parse(full_name);
      if (name.bundle_name() == bundle_name) {
        BundleGuide& bundle_guide = *bundle_file->add_guides();
        bundle_guide.set_name(name.relative_name());
        *bundle_guide.mutable_def() = guide_map_[full_name].def;
      }
    }
  }

  std::shared_ptr<std::vector<std::string>> guide_names() const override {
    return guide_names_;
  }

  std::optional<GuideItem> GetGuide(const std::string& guide_name) override {
    NameInfo name_info = GetNameInfo(guide_name);
    if (name_info.is_cm360_variations) {
      GuideItem item;
      item.name = guide_name;
      auto* s = item.def.add_sections();
      NameInfo base_name;
      base_name.base_name = name_info.base_name;
      base_name.is_level_variations = name_info.is_level_variations;

      s->add_playlists(base_name.GetFullName());
      auto add_item = [&](float cm) {
        base_name.cm_per_360 = cm;
        s->add_playlists(base_name.GetFullName());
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

      return item;
    }

    auto it = guide_map_.find(name_info.base_name);
    if (it != guide_map_.end()) {
      GuideItem item = it->second;
      item.name = guide_name;
      return item;
    }

    return {};
  }

  std::string QuickCopyGuide(const std::string& guide_name,
                             const std::string& bundle_name) override {
    auto guide = GetGuide(guide_name);
    if (!guide) {
      return "";
    }

    ResourceName name = ResourceName::Parse(guide_name + " Copy");
    *name.mutable_bundle_name() = bundle_name;
    auto taken_names = GetAllRelativeNamesInBundle(name.bundle_name());
    *name.mutable_relative_name() = MakeUniqueName(name.relative_name(), taken_names);

    UpdateGuide(name.full_name(), guide->def);

    return name.full_name();
  }

  std::vector<std::string> GetAllRelativeNamesInBundle(const std::string& bundle_name) override {
    std::vector<std::string> names;
    for (const GuideItem& playlist : *guides_) {
      ResourceName name = ResourceName::Parse(playlist.name);
      if (name.bundle_name() == bundle_name) {
        names.push_back(name.relative_name());
      }
    }
    return names;
  }

  void SetCurrentGuide(const std::string& name) override {
    current_guide_name_ = name;
  }

  const std::string& current_guide_name() const override {
    return current_guide_name_;
  }

  void UpdateGuide(const std::string& name, const GuideDef& raw_def) override {
    NameInfo info = GetNameInfo(name);
    if (info.HasDynamicSuffix()) {
      assert(false && "Trying to update guide with dynamic suffix");
      return;
    }

    // Normalize all dynamic names getting stored.
    GuideDef def = raw_def;
    for (auto& section : *def.mutable_sections()) {
      for (int i = 0; i < section.guides_size(); ++i) {
        NormalizeName(section.mutable_guides(i));
      }
      for (int i = 0; i < section.playlists_size(); ++i) {
        NormalizeName(section.mutable_playlists(i));
      }
    }

    auto& g = guide_map_[name];
    g.name = name;
    g.def = def;
    UpdateGuideListFromMap();
    dirty_bundles_.insert(GetBundleName(name));
  }

  bool DeleteGuide(const std::string& name) override {
    guide_map_.erase(name);
    UpdateGuideListFromMap();
    dirty_bundles_.insert(GetBundleName(name));
    return true;
  }

  bool RenameGuide(const std::string& old_name, const std::string& new_name) override {
    NameInfo old_info = GetNameInfo(old_name);
    NameInfo new_info = GetNameInfo(new_name);
    if (old_info.HasDynamicSuffix() || new_info.HasDynamicSuffix()) {
      assert(false && "Trying to rename guide with dynamic suffix");
      return false;
    }

    if (old_name == new_name || guide_map_.contains(new_name)) {
      return false;
    }
    auto it = guide_map_.find(old_name);
    if (it == guide_map_.end()) {
      return false;
    }
    if (current_guide_name_ == old_name) {
      current_guide_name_ = new_name;
    }
    GuideDef def = it->second.def;
    guide_map_.erase(it);

    auto& new_guide = guide_map_[new_name];
    new_guide.name = new_name;
    new_guide.def = def;
    dirty_bundles_.insert(GetBundleName(old_name));
    dirty_bundles_.insert(GetBundleName(new_name));
    UpdateGuideListFromMap();
    RenameGuideInAllGuides(old_name, new_name);

    for (auto& listener : rename_listeners_) {
      listener(old_name, new_name);
    }

    return true;
  }

  std::unordered_set<std::string> GetDirtyBundles() override {
    return dirty_bundles_;
  }

  void ClearDirtyBundles() override {
    dirty_bundles_.clear();
  }

  void RenamePlaylistInAllGuides(const std::string& old_name,
                                 const std::string& new_name) override {
    RenameGuideItems(old_name, new_name, /*is_playlist=*/true, [](const NameInfo& info) {
      return !info.is_level_variations && !info.is_cm360_variations;
    });
  }

  void RenameScenarioInAllGuides(const std::string& old_name,
                                 const std::string& new_name) override {
    std::string old_base_name = GetNameInfo(old_name).base_name;
    std::string new_base_name = GetNameInfo(new_name).base_name;
    if (old_base_name.empty() || old_base_name == new_base_name) {
      return;
    }

    NameInfo current_info = GetNameInfo(current_guide_name_);
    if (current_info.base_name == old_base_name && current_info.is_level_variations &&
        current_info.is_cm360_variations) {
      current_info.base_name = new_base_name;
      current_guide_name_ = current_info.GetFullName();
    }

    auto guides_copy = guides_;
    for (const GuideItem& guide : *guides_copy) {
      bool changed = false;
      GuideDef def = guide.def;
      for (auto& section : *def.mutable_sections()) {
        for (std::string& name : *section.mutable_playlists()) {
          NameInfo item_name_info = GetNameInfo(name);
          if (item_name_info.base_name == old_base_name &&
              (item_name_info.is_level_variations || item_name_info.is_cm360_variations)) {
            changed = true;
            item_name_info.base_name = new_base_name;
            name = item_name_info.GetFullName();
          }
        }
        for (std::string& name : *section.mutable_guides()) {
          NameInfo item_name_info = GetNameInfo(name);
          if (item_name_info.base_name == old_base_name && item_name_info.is_level_variations &&
              item_name_info.is_cm360_variations) {
            changed = true;
            item_name_info.base_name = new_base_name;
            name = item_name_info.GetFullName();
          }
        }
      }

      if (changed) {
        UpdateGuide(guide.name, def);
      }
    }
  }

  template <typename Predicate>
  void RenameGuideItems(const std::string& old_name,
                        const std::string& new_name,
                        bool is_playlist,
                        Predicate should_rename) {
    std::string old_base_name = GetNameInfo(old_name).base_name;
    std::string new_base_name = GetNameInfo(new_name).base_name;
    if (old_base_name.empty() || old_base_name == new_base_name) {
      return;
    }

    auto guides_copy = guides_;
    for (const GuideItem& guide : *guides_copy) {
      bool changed = false;
      GuideDef def = guide.def;
      for (auto& section : *def.mutable_sections()) {
        auto& names = is_playlist ? *section.mutable_playlists() : *section.mutable_guides();
        for (std::string& name : names) {
          NameInfo item_name_info = GetNameInfo(name);
          if (item_name_info.base_name == old_base_name && should_rename(item_name_info)) {
            changed = true;
            item_name_info.base_name = new_base_name;
            name = item_name_info.GetFullName();
          }
        }
      }

      if (changed) {
        UpdateGuide(guide.name, def);
      }
    }
  }

  // Renames references to the guide from within guides.
  void RenameGuideInAllGuides(const std::string& old_name, const std::string& new_name) {
    RenameGuideItems(old_name, new_name, /*is_playlist=*/false, [](const NameInfo& info) {
      return !(info.is_level_variations && info.is_cm360_variations);
    });
  }

  void RegisterRenameListener(std::function<void(const std::string& old_name,
                                                 const std::string& new_name)> listener) override {
    rename_listeners_.push_back(std::move(listener));
  }

  void RegisterSetttingManager(SettingsManager* settings_manager) override {
    settings_manager_ = settings_manager;
  }

 private:
  void UpdateGuideListFromMap() {
    auto new_guides = std::make_shared<std::vector<GuideItem>>();
    auto new_guide_names = std::make_shared<std::vector<std::string>>();
    new_guides->reserve(guide_map_.size());
    new_guide_names->reserve(guide_map_.size());
    for (auto& entry : guide_map_) {
      new_guides->push_back(entry.second);
      new_guide_names->push_back(entry.second.name);
    }
    std::sort(new_guides->begin(),
              new_guides->end(),
              [](const GuideItem& lhs, const GuideItem& rhs) { return lhs.name < rhs.name; });
    std::sort(new_guide_names->begin(),
              new_guide_names->end(),
              [](const std::string& lhs, const std::string& rhs) { return lhs < rhs; });

    guides_ = new_guides;
    guide_names_ = new_guide_names;
  }

  std::shared_ptr<std::vector<GuideItem>> guides_;
  std::shared_ptr<std::vector<std::string>> guide_names_;
  absl::flat_hash_map<std::string, GuideItem> guide_map_;
  std::unordered_set<std::string> dirty_bundles_;
  std::vector<std::function<void(const std::string& old_name, const std::string& new_name)>>
      rename_listeners_;
  std::string current_guide_name_;
  SettingsManager* settings_manager_ = nullptr;
};

}  // namespace

std::unique_ptr<GuideManager> CreateGuideManager() {
  return std::make_unique<GuideManagerImpl>();
}

}  // namespace aim
