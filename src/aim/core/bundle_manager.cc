#include "bundle_manager.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

#include "absl/algorithm/container.h"
#include "absl/cleanup/cleanup.h"
#include "absl/strings/match.h"
#include "absl/strings/strip.h"
#include "aim/common/collections.h"
#include "aim/common/files.h"
#include "aim/common/log.h"
#include "aim/core/file_system.h"
#include "aim/core/guide_manager.h"
#include "aim/core/playlist_manager.h"
#include "aim/core/scenario_manager.h"
#include "miniz.h"

namespace aim {
namespace {

constexpr const char* kBundleFileNameSuffix = ".bundle.json";
constexpr const char* kBundlePackFileNameSuffix = ".pack.bin";
constexpr const char* kDefaultBundlePackUrl = "https://github.com/mjohns/FpsAimForgeBundles";

bool IsValidBundleNameChar(char c) {
  return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

void AddBundlesFromDirectory(
    const std::filesystem::path& base_dir,
    std::unordered_map<std::string, std::filesystem::path>* bundle_path_map,
    std::unordered_map<std::string, std::filesystem::path>* bundle_pack_path_map,
    std::vector<std::string>* error_messages) {
  std::error_code ec;
  if (!std::filesystem::exists(base_dir, ec) || ec) {
    return;
  }

  for (const auto& entry : std::filesystem::directory_iterator(base_dir, ec)) {
    std::string filename = entry.path().filename().string();
    if (filename.ends_with(kBundleFileNameSuffix)) {
      std::string bundle_name(absl::StripSuffix(filename, kBundleFileNameSuffix));
      if (IsValidBundleName(bundle_name)) {
        (*bundle_path_map)[bundle_name] = entry.path();
      } else {
        error_messages->push_back(std::format("Invalid bundle name \"{}\"", bundle_name));
      }
    }
    if (filename.ends_with(kBundlePackFileNameSuffix)) {
      std::string bundle_pack_name(absl::StripSuffix(filename, kBundlePackFileNameSuffix));
      if (IsValidBundlePackName(bundle_pack_name)) {
        (*bundle_pack_path_map)[bundle_pack_name] = entry.path();
      } else {
        error_messages->push_back(std::format("Invalid bundle pack name \"{}\"", bundle_pack_name));
      }
    }
  }
}

bool BundleInfoNameLessThan(const BundleInfo& lhs, const BundleInfo& rhs) {
  return lhs.bundle_name() < rhs.bundle_name();
}

bool BundlePackInfoNameLessThan(const BundlePackInfo& lhs, const BundlePackInfo& rhs) {
  return lhs.bundle_pack_name() < rhs.bundle_pack_name();
}

std::unordered_map<std::string, BundlePack> LoadBundlePackFiles(
    const std::unordered_map<std::string, std::filesystem::path>& bundle_pack_path_map,
    std::unordered_map<std::string, BundlePackInfo>& info_map,
    std::vector<std::string>* error_messages) {
  std::unordered_map<std::string, BundlePack> result;
  for (auto& entry : bundle_pack_path_map) {
    std::string pack_name = entry.first;
    auto it = info_map.find(pack_name);
    if (it != info_map.end()) {
      bool archived = it->second.archived();
      if (archived) {
        continue;
      }
    }

    BundlePack pack;
    if (!ReadBinaryMessageFromFile(entry.second, &pack)) {
      std::string message = std::format(
          "Unable to parse bundle pack {} at path {}", pack_name, entry.second.string());
      Logger::get()->warn(message);
      error_messages->push_back(message);
      continue;
    }

    result[pack_name] = pack;

    if (it != info_map.end()) {
      it->second.clear_bundle_names();
      for (const auto& bundle : pack.items()) {
        if (!IsValidBundleName(bundle.name())) {
          Logger::get()->warn(
              "Skipping invalid bundle name \"{}\" in pack \"{}\"", bundle.name(), pack_name);
          continue;
        }
        *it->second.add_bundle_names() = bundle.name();
      }
    }
  }

  return result;
}

std::unordered_map<std::string, BundleFile> GetBundlesFromPacks(
    const std::unordered_map<std::string, BundlePack>& pack_map,
    const std::unordered_map<std::string, BundleInfo>& bundle_info_map,
    std::unordered_map<std::string, LoadedBundleDetails>& loaded_bundle_details_map) {
  std::unordered_map<std::string, BundleFile> result;
  for (const auto& entry : pack_map) {
    for (const auto& bundle : entry.second.items()) {
      if (!IsValidBundleName(bundle.name())) {
        Logger::get()->warn(
            "Skipping invalid bundle name \"{}\" in pack \"{}\"", bundle.name(), entry.first);
        continue;
      }
      auto it = bundle_info_map.find(bundle.name());
      auto& details = loaded_bundle_details_map[bundle.name()];
      details.bundle_packs.push_back(entry.first);
      if (it == bundle_info_map.end()) {
        // No special options for bundle. Always include.
        result[bundle.name()] = bundle.file();
        details.loaded_from_bundle_pack = entry.first;
        continue;
      }
      const BundleInfo& info = it->second;
      if (info.archived()) {
        continue;
      }
      const std::string& pack_name = entry.first;
      if (info.has_bundle_pack_name() && info.bundle_pack_name() != pack_name) {
        // Not the correct pack for this bundle.
        continue;
      }
      result[bundle.name()] = bundle.file();
      details.loaded_from_bundle_pack = entry.first;
    }
  }
  return result;
}

class BundleManagerImpl : public BundleManager {
 public:
  explicit BundleManagerImpl(FileSystem* fs,
                             PlaylistManager* playlist_manager,
                             ScenarioManager* scenario_manager,
                             GuideManager* guide_manager)
      : fs_(fs),
        playlist_manager_(playlist_manager),
        scenario_manager_(scenario_manager),
        guide_manager_(guide_manager),
        bundle_info_file_path_(fs->GetUserDataPath("bundles/bundles.json")) {}

  std::vector<std::string> LoadBundlesFromDisk() override {
    // Stopwatch s;
    // s.Start();
    bundle_info_map_.clear();
    bundle_pack_info_map_.clear();
    loaded_bundle_details_map_.clear();

    std::vector<std::string> error_messages;
    Stopwatch stopwatch;
    stopwatch.Start();
    bool print_times = false;

    BundleInfoFile bundle_info_file;
    if (std::filesystem::exists(bundle_info_file_path_)) {
      if (!ReadJsonMessageFromFile(bundle_info_file_path_, &bundle_info_file)) {
        Logger::get()->warn("Unable to parse bundles.json");
        error_messages.push_back("Unable to parse bundles.json");
      }
    }

    if (print_times) {
      std::cout << std::format("Loaded bundles.json: {:.2f}s", stopwatch.GetElapsedSeconds())
                << std::endl;
    }

    for (const auto& bundle_info : bundle_info_file.bundles()) {
      if (!IsValidBundleName(bundle_info.bundle_name())) {
        Logger::get()->warn("Skipping invalid bundle name in bundles.json: \"{}\"",
                            bundle_info.bundle_name());
        error_messages.push_back(
            std::format("Invalid bundle name \"{}\"", bundle_info.bundle_name()));
        continue;
      }
      bundle_info_map_[bundle_info.bundle_name()] = bundle_info;
      if (bundle_info.bundle_name() == kUserBundleName) {
        bundle_info_map_[bundle_info.bundle_name()].clear_readonly();
      }
    }
    for (const auto& bundle_pack_info : bundle_info_file.bundle_packs()) {
      if (!IsValidBundlePackName(bundle_pack_info.bundle_pack_name())) {
        Logger::get()->warn("Skipping invalid bundle pack name in bundles.json: \"{}\"",
                            bundle_pack_info.bundle_pack_name());
        error_messages.push_back(
            std::format("Invalid bundle pack name \"{}\"", bundle_pack_info.bundle_pack_name()));
        continue;
      }
      bundle_pack_info_map_[bundle_pack_info.bundle_pack_name()] = bundle_pack_info;
    }
    BundlePackInfo& default_pack_info = bundle_pack_info_map_[kDefaultBundlePackName];
    if (default_pack_info.bundle_pack_name().empty()) {
      // Not present. Initialize default bundle pack info.
      default_pack_info.set_bundle_pack_name(kDefaultBundlePackName);
      default_pack_info.set_source_url(kDefaultBundlePackUrl);
      default_pack_info.set_automatically_check_for_updates(true);
    }

    std::unordered_map<std::string, std::filesystem::path> bundle_path_map;
    std::unordered_map<std::string, std::filesystem::path> bundle_pack_path_map;
    AddBundlesFromDirectory(
        fs_->GetUserDataPath("bundles"), &bundle_path_map, &bundle_pack_path_map, &error_messages);

    if (print_times) {
      std::cout << std::format("Read file paths: {:.2f}s", stopwatch.GetElapsedSeconds())
                << std::endl;
    }

    std::unordered_map<std::string, BundlePack> pack_map =
        LoadBundlePackFiles(bundle_pack_path_map, bundle_pack_info_map_, &error_messages);

    if (print_times) {
      std::cout << std::format("Load bundle pack files: {:.2f}s", stopwatch.GetElapsedSeconds())
                << std::endl;
    }

    std::unordered_map<std::string, BundleFile> bundle_map =
        GetBundlesFromPacks(pack_map, bundle_info_map_, loaded_bundle_details_map_);

    if (print_times) {
      std::cout << std::format("Get bundles from packs: {:.2f}s", stopwatch.GetElapsedSeconds())
                << std::endl;
    }

    // Individual bundle files always overwrite the same bundle found in a pack.
    // If a bundle becomes writable and changes are made, the changes will always be in
    // an individual bundle file within the user bundles folder.
    for (auto& entry : bundle_path_map) {
      std::string bundle_name = entry.first;
      std::filesystem::path bundle_path = entry.second;

      BundleFile bundle_file;
      if (ReadJsonMessageFromFile(bundle_path, &bundle_file)) {
        bundle_map[bundle_name] = bundle_file;
        loaded_bundle_details_map_[bundle_name].loaded_from_file = true;
      } else {
        error_messages.push_back(std::format("Unable to parse bundle \"{}\"", bundle_name));
      }
    }

    if (print_times) {
      std::cout << std::format("Read bundle files: {:.2f}s", stopwatch.GetElapsedSeconds())
                << std::endl;
    }

    scenario_manager_->StartReload();
    playlist_manager_->StartReload();
    guide_manager_->StartReload();

    for (auto& entry : bundle_map) {
      std::string bundle_name = entry.first;
      BundleInfo& info = bundle_info_map_[bundle_name];
      if (info.bundle_name().empty()) {
        // Initialize unknown bundles to be readonly.
        info.set_bundle_name(bundle_name);
        info.set_readonly(true);
      }

      if (info.archived()) {
        continue;
      }

      scenario_manager_->LoadScenariosFromBundle(bundle_name, entry.second);
      playlist_manager_->LoadPlaylistsFromBundle(bundle_name, entry.second);
      guide_manager_->LoadGuidesFromBundle(bundle_name, entry.second);
    }

    scenario_manager_->FinishReload();
    playlist_manager_->FinishReload();
    guide_manager_->FinishReload();

    if (print_times) {
      std::cout << std::format("Total time: {:.2f}s", stopwatch.GetElapsedSeconds()) << std::endl;
    }
    // std::cout << std::format("Loading bundles took {}ms", s.GetElapsedMicros() / 1000) <<
    // std::endl;
    return error_messages;
  }

  bool SaveBundle(const std::string& bundle_name) override {
    if (!IsValidBundleName(bundle_name)) {
      Logger::get()->warn("Refusing to save bundle with invalid name \"{}\"", bundle_name);
      return false;
    }
    auto bundle_path = GetMutableBundleFilePath(bundle_name);
    if (!bundle_path) {
      return false;
    }
    auto existing_bundle_info = GetBundleInfo(bundle_name);
    if (existing_bundle_info) {
      bool is_readonly = existing_bundle_info->readonly();
      if (is_readonly) {
        return false;
      }
    } else {
      // Create the new bundle as writable.
      BundleInfo new_info;
      new_info.set_bundle_name(bundle_name);
      UpdateBundleInfo(new_info);
    }
    BundleFile bundle_file;
    playlist_manager_->AddPlaylistsForBundle(bundle_name, &bundle_file);
    scenario_manager_->AddScenariosForBundle(bundle_name, &bundle_file);
    guide_manager_->AddGuidesForBundle(bundle_name, &bundle_file);
    return WriteJsonMessageToFile(*bundle_path, bundle_file);
  }

  bool CopyBundle(const std::string& source_bundle_name,
                  const std::string& target_bundle_name) override {
    if (!IsValidBundleName(source_bundle_name) || !IsValidBundleName(target_bundle_name)) {
      Logger::get()->warn("Refusing to copy bundle with invalid name \"{}\" -> \"{}\"",
                          source_bundle_name,
                          target_bundle_name);
      return false;
    }
    auto target_path = GetMutableBundleFilePath(target_bundle_name);
    if (!target_path) {
      return false;
    }
    std::string source_bundle_prefix = source_bundle_name + " ";
    std::string target_bundle_prefix = target_bundle_name + " ";

    BundleFile bundle_file;
    playlist_manager_->AddPlaylistsForBundle(source_bundle_name, &bundle_file);
    scenario_manager_->AddScenariosForBundle(source_bundle_name, &bundle_file);
    guide_manager_->AddGuidesForBundle(source_bundle_name, &bundle_file);

    auto change_bundle_name = [&](const std::string& name) {
      std::string_view result_view = name;
      if (!absl::ConsumePrefix(&result_view, source_bundle_prefix)) {
        return name;
      }
      return absl::StrCat(target_bundle_prefix, result_view);
    };

    // Update any internal references to the old bundle name to point to the new bundle.

    for (BundleScenario& s : *bundle_file.mutable_scenarios()) {
      if (s.def().reference_def().scenario_name().starts_with(source_bundle_prefix)) {
        s.mutable_def()->mutable_reference_def()->set_scenario_name(
            change_bundle_name(s.def().reference_def().scenario_name()));
      }
    }

    for (BundlePlaylist& p : *bundle_file.mutable_playlists()) {
      for (PlaylistItem& item : *p.mutable_def()->mutable_items()) {
        if (item.scenario().starts_with(source_bundle_prefix)) {
          item.set_scenario(change_bundle_name(item.scenario()));
        }
      }
      if (p.def().levels().base_scenario().starts_with(source_bundle_prefix)) {
        p.mutable_def()->mutable_levels()->set_base_scenario(
            change_bundle_name(p.def().levels().base_scenario()));
      }
    }

    for (BundleGuide& g : *bundle_file.mutable_guides()) {
      for (GuideSection& section : *g.mutable_def()->mutable_sections()) {
        for (std::string& playlist : *section.mutable_playlists()) {
          if (playlist.starts_with(source_bundle_prefix)) {
            playlist = change_bundle_name(playlist);
          }
        }
        for (std::string& guide : *section.mutable_guides()) {
          if (guide.starts_with(source_bundle_prefix)) {
            guide = change_bundle_name(guide);
          }
        }
      }
    }

    bool saved = WriteJsonMessageToFile(*target_path, bundle_file);
    if (saved) {
      LoadBundlesFromDisk();
    }
    return saved;
  }

  std::unordered_set<std::string> GetDirtyBundles() override {
    std::unordered_set<std::string> dirty_bundles;
    InsertAll(&dirty_bundles, scenario_manager_->GetDirtyBundles());
    InsertAll(&dirty_bundles, playlist_manager_->GetDirtyBundles());
    InsertAll(&dirty_bundles, guide_manager_->GetDirtyBundles());
    return dirty_bundles;
  }

  bool SaveDirtyBundles() override {
    auto dirty_bundles = GetDirtyBundles();
    bool some_failed = false;
    for (const std::string& bundle_name : dirty_bundles) {
      if (!SaveBundle(bundle_name)) {
        some_failed = true;
      }
    }

    // TODO: Maybe only clear the bundles that were actually saved.
    scenario_manager_->ClearDirtyBundles();
    playlist_manager_->ClearDirtyBundles();
    guide_manager_->ClearDirtyBundles();

    return !some_failed;
  }

  std::vector<std::string> GetBundleNames() override {
    std::vector<std::string> names;
    for (auto& entry : bundle_info_map_) {
      if (!entry.second.archived()) {
        names.push_back(entry.first);
      }
    }
    if (names.empty()) {
      names.push_back(kUserBundleName);
    }
    absl::c_sort(names);
    return names;
  }

  std::vector<std::string> GetWritableBundleNames() override {
    std::vector<std::string> names;
    for (auto& entry : bundle_info_map_) {
      if (!entry.second.readonly() && !entry.second.archived()) {
        names.push_back(entry.first);
      }
    }
    if (names.empty()) {
      names.push_back(kUserBundleName);
    }
    absl::c_sort(names);
    return names;
  }

  std::string GetDefaultWritableBundleName() override {
    auto bundles = GetWritableBundleNames();
    return bundles.size() > 0 ? bundles[0] : kUserBundleName;
  }

  void UpdateBundleInfo(const BundleInfo& original_info) override {
    if (!IsValidBundleName(original_info.bundle_name())) {
      assert(false && "Saving bundle with invalid name");
      return;
    }
    BundleInfo& info = bundle_info_map_[original_info.bundle_name()];
    info = original_info;
    if (info.bundle_name() == kUserBundleName) {
      info.clear_readonly();
    }
    SaveBundlesJsonFile();
  }

  void UpdateBundlePackInfo(const BundlePackInfo& original_info,
                            const std::string& remove_old_pack_name) override {
    if (!IsValidBundlePackName(original_info.bundle_pack_name())) {
      Logger::get()->warn("Refusing to save bundle pack with invalid name \"{}\"",
                          original_info.bundle_pack_name());
      return;
    }
    if (!remove_old_pack_name.empty()) {
      bundle_pack_info_map_.erase(remove_old_pack_name);
    }
    BundlePackInfo& info = bundle_pack_info_map_[original_info.bundle_pack_name()];
    info = original_info;
    SaveBundlesJsonFile();
  }

  void DeleteBundlePack(const std::string& pack_name) override {
    if (!IsValidBundlePackName(pack_name)) {
      Logger::get()->warn("Refusing to delete bundle pack with invalid name \"{}\"", pack_name);
      return;
    }
    auto pack_path =
        ResolveFileUnderDirectory(fs_->GetUserDataPath("bundles"), pack_name + ".pack.bin");
    if (!pack_path) {
      return;
    }
    bundle_pack_info_map_.erase(pack_name);
    std::error_code ec;
    std::filesystem::remove(*pack_path, ec);
    SaveBundlesJsonFile();
    LoadBundlesFromDisk();
  }

  const LoadedBundleDetails& GetLoadedBundleDetails(const std::string& bundle_name) override {
    return loaded_bundle_details_map_[bundle_name];
  }

  void DeleteBundle(const std::string& bundle_name) override {
    if (!IsValidBundleName(bundle_name)) {
      Logger::get()->warn("Refusing to delete bundle with invalid name \"{}\"", bundle_name);
      return;
    }
    auto bundle_path = GetMutableBundleFilePath(bundle_name);
    if (!bundle_path) {
      return;
    }
    bundle_info_map_.erase(bundle_name);
    MoveFileToTrash(*bundle_path);
    SaveBundlesJsonFile();
    LoadBundlesFromDisk();
  }

  std::optional<BundleInfo> GetBundleInfo(const std::string& bundle_name) override {
    auto it = bundle_info_map_.find(bundle_name);
    if (it != bundle_info_map_.end()) {
      if (it->second.bundle_name() == kUserBundleName) {
        // Make sure user bundle is never marked readonly.
        it->second.clear_readonly();
      }
      return it->second;
    }
    return {};
  }

  std::vector<BundleInfo> GetBundleInfos() override {
    std::vector<BundleInfo> result;
    result.reserve(bundle_info_map_.size());
    for (const auto& entry : bundle_info_map_) {
      BundleInfo info = entry.second;
      if (info.bundle_name() == kUserBundleName) {
        info.clear_readonly();
      }
      result.push_back(info);
    }
    absl::c_sort(result, &BundleInfoNameLessThan);
    return result;
  }

  bool IsBundleReadonly(const std::string& bundle_name) override {
    if (bundle_name == kUserBundleName) {
      return false;
    }
    auto it = bundle_info_map_.find(bundle_name);
    if (it != bundle_info_map_.end()) {
      return it->second.readonly();
    }
    return false;
  }

  std::optional<BundlePackInfo> GetBundlePackInfo(const std::string& pack_name) override {
    auto it = bundle_pack_info_map_.find(pack_name);
    if (it != bundle_pack_info_map_.end()) {
      return it->second;
    }
    return {};
  }

  std::vector<std::string> GetBundlePackNames() override {
    std::vector<std::string> names;
    for (auto& entry : bundle_pack_info_map_) {
      names.push_back(entry.first);
    }
    absl::c_sort(names);
    return names;
  }

 private:
  std::optional<std::filesystem::path> GetMutableBundleFilePath(const std::string& bundle_name) {
    if (!IsValidBundleName(bundle_name)) {
      return std::nullopt;
    }
    return ResolveFileUnderDirectory(fs_->GetUserDataPath("bundles"),
                                     bundle_name + kBundleFileNameSuffix);
  }

  // Saves the bundle metadata file containing info about the bundles avaialable.
  void SaveBundlesJsonFile() {
    BundleInfoFile file;
    for (auto& entry : bundle_info_map_) {
      *file.add_bundles() = entry.second;
    }
    for (auto& entry : bundle_pack_info_map_) {
      *file.add_bundle_packs() = entry.second;
    }
    absl::c_sort(*file.mutable_bundles(), &BundleInfoNameLessThan);
    absl::c_sort(*file.mutable_bundle_packs(), &BundlePackInfoNameLessThan);
    WriteJsonMessageToFile(bundle_info_file_path_, file);
  }

  FileSystem* fs_;
  PlaylistManager* playlist_manager_;
  ScenarioManager* scenario_manager_;
  GuideManager* guide_manager_;
  std::filesystem::path bundle_info_file_path_;

  std::unordered_map<std::string, BundleInfo> bundle_info_map_;
  std::unordered_map<std::string, BundlePackInfo> bundle_pack_info_map_;
  std::unordered_map<std::string, LoadedBundleDetails> loaded_bundle_details_map_;
};

}  // namespace

std::unique_ptr<BundleManager> CreateBundleManager(FileSystem* fs,
                                                   PlaylistManager* playlist_manager,
                                                   ScenarioManager* scenario_manager,
                                                   GuideManager* guide_manager) {
  return std::make_unique<BundleManagerImpl>(fs, playlist_manager, scenario_manager, guide_manager);
}

bool IsValidBundleName(const std::string& bundle_name) {
  if (bundle_name.empty()) {
    return false;
  }
  for (char c : bundle_name) {
    if (!IsValidBundleNameChar(c)) {
      return false;
    }
  }
  return IsSafeFileName(bundle_name);
}

bool IsValidBundlePackName(const std::string& pack_name) {
  return IsSafeFileName(pack_name);
}

namespace {

constexpr size_t kMaxZipEntryPreReserveBytes = 4ULL * 1024ULL * 1024ULL;

struct BoundedZipExtractState {
  std::string content;
  size_t max_bytes = 0;
  bool limit_exceeded = false;
};

size_t BoundedZipWriteCallback(void* opaque, mz_uint64 /*file_ofs*/, const void* buf, size_t n) {
  auto* state = static_cast<BoundedZipExtractState*>(opaque);
  if (state->content.size() > state->max_bytes || n > state->max_bytes - state->content.size()) {
    state->limit_exceeded = true;
    state->content.clear();
    return 0;
  }
  state->content.append(static_cast<const char*>(buf), n);
  return n;
}

}  // namespace

std::shared_ptr<BundlePack> ConvertZipToBundlePack(const std::string& zip_content) {
  mz_zip_archive zip_archive;
  memset(&zip_archive, 0, sizeof(zip_archive));

  if (!mz_zip_reader_init_mem(&zip_archive, zip_content.data(), zip_content.size(), 0)) {
    Logger::get()->warn("Failed to initialize zip reader from memory buffer.");
    return {};
  }
  auto zip_cleanup = absl::MakeCleanup([&]() { mz_zip_reader_end(&zip_archive); });

  mz_uint num_files = mz_zip_reader_get_num_files(&zip_archive);
  if (num_files > kMaxBundlePackZipEntries) {
    Logger::get()->warn(
        "Refusing bundle pack zip with {} entries (max {})", num_files, kMaxBundlePackZipEntries);
    return {};
  }

  std::unordered_set<std::string> added_bundles;
  size_t total_decompressed_bytes = 0;

  std::shared_ptr<BundlePack> pack = std::make_shared<BundlePack>();
  for (mz_uint i = 0; i < num_files; ++i) {
    mz_zip_archive_file_stat file_stat;
    if (!mz_zip_reader_file_stat(&zip_archive, i, &file_stat)) {
      continue;
    }

    if (mz_zip_reader_is_file_a_directory(&zip_archive, i)) {
      continue;
    }

    std::string filename = file_stat.m_filename;
    if (!filename.ends_with(kBundleFileNameSuffix)) {
      continue;
    }
    // Strip off any path portion (handle both POSIX '/' and Windows '\' separators).
    size_t last_sep = filename.find_last_of("/\\");
    if (last_sep != std::string::npos) {
      filename = filename.substr(last_sep + 1);
    }
    std::string bundle_name(absl::StripSuffix(filename, kBundleFileNameSuffix));
    if (!IsValidBundleName(bundle_name) || bundle_name == kUserBundleName) {
      Logger::get()->warn("Skipping invalid bundle name from zip: \"{}\"", bundle_name);
      continue;
    }
    bool inserted = added_bundles.insert(bundle_name).second;
    if (!inserted) {
      // Skip duplicates.
      continue;
    }

    const size_t remaining_budget = kMaxBundlePackZipTotalBytes - total_decompressed_bytes;
    const size_t entry_max_bytes = std::min(kMaxBundlePackZipEntryBytes, remaining_budget);
    if (file_stat.m_uncomp_size > entry_max_bytes) {
      Logger::get()->warn(
          "Refusing bundle pack zip entry \"{}\" with uncompressed size {} exceeding limit {}",
          bundle_name,
          static_cast<uint64_t>(file_stat.m_uncomp_size),
          entry_max_bytes);
      return {};
    }

    BoundedZipExtractState extract_state;
    extract_state.max_bytes = entry_max_bytes;
    extract_state.content.reserve(std::min<size_t>(static_cast<size_t>(file_stat.m_uncomp_size),
                                                   kMaxZipEntryPreReserveBytes));

    mz_bool ok = mz_zip_reader_extract_to_callback(
        &zip_archive, i, BoundedZipWriteCallback, &extract_state, 0);
    if (extract_state.limit_exceeded) {
      Logger::get()->warn(
          "Aborting bundle pack zip extraction: entry \"{}\" exceeded decompressed size limit {}",
          bundle_name,
          entry_max_bytes);
      return {};
    }
    if (!ok) {
      // Failed to extract the file.
      added_bundles.erase(bundle_name);
      continue;
    }

    total_decompressed_bytes += extract_state.content.size();

    auto* item = pack->add_items();
    item->set_name(bundle_name);
    if (!JsonToMessage(extract_state.content, item->mutable_file())) {
      added_bundles.erase(bundle_name);
      pack->mutable_items()->RemoveLast();
      continue;
    }
  }

  return pack;
}

namespace {

bool IsValidGithubSegment(std::string_view segment) {
  if (segment.empty() || segment == "." || segment == "..") {
    return false;
  }
  for (char c : segment) {
    unsigned char uc = static_cast<unsigned char>(c);
    bool ok = std::isalnum(uc) || c == '_' || c == '.' || c == '-';
    if (!ok) {
      return false;
    }
  }
  return true;
}

}  // namespace

std::string GetGithubRepoNameFromUrl(const std::string& url) {
  constexpr std::string_view kBaseUrl = "https://github.com/";
  if (!absl::StartsWithIgnoreCase(url, kBaseUrl)) {
    return "";
  }
  std::string_view remainder = std::string_view(url).substr(kBaseUrl.size());
  if (remainder.ends_with('/')) {
    remainder.remove_suffix(1);
  }
  remainder = absl::StripSuffix(remainder, ".git");

  size_t slash = remainder.find('/');
  if (slash == std::string_view::npos) {
    return "";
  }
  if (remainder.find('/', slash + 1) != std::string_view::npos) {
    return "";
  }

  std::string_view owner = remainder.substr(0, slash);
  std::string_view repo = remainder.substr(slash + 1);
  if (!IsValidGithubSegment(owner) || !IsValidGithubSegment(repo)) {
    return "";
  }
  return std::format("{}/{}", owner, repo);
}

}  // namespace aim
