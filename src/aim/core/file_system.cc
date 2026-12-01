#include "file_system.h"

#include <filesystem>

#include "SDL3/SDL_filesystem.h"
#include "absl/flags/flag.h"
#include "aim/common/files.h"
#include "aim/common/log.h"

ABSL_FLAG(std::string, af_user_path, "", "An explicit path to use for the user folder.");
ABSL_FLAG(std::string, af_user_app_name, "FpsAimForge", "App name to use for the user folder.");

namespace aim {
namespace {

constexpr const char* kOrgName = "";

}  // namespace

FileSystem::FileSystem() {
  std::string explicit_user_path = absl::GetFlag(FLAGS_af_user_path);
  std::string app_name = absl::GetFlag(FLAGS_af_user_app_name);

  if (!explicit_user_path.empty()) {
    pref_dir_ = explicit_user_path;
  } else {
    char* sdl_pref_path = SDL_GetPrefPath(kOrgName, app_name.c_str());
    if (sdl_pref_path != nullptr) {
      pref_dir_ = sdl_pref_path;
      SDL_free(sdl_pref_path);
    }
  }

  const char* sdl_base_path = SDL_GetBasePath();
  if (sdl_base_path != nullptr) {
    base_dir_ = sdl_base_path;
  }
  if (!pref_dir_.empty()) {
    CreateDirectories(pref_dir_);
  }
}

FileSystem::FileSystem(const std::filesystem::path& base_dir, const std::filesystem::path& pref_dir)
    : pref_dir_(pref_dir), base_dir_(base_dir) {
  CreateDirectories(pref_dir_);
}

std::filesystem::path FileSystem::GetUserDataPath(const std::filesystem::path& file_name) {
  auto resolved = ResolvePathUnderDirectory(pref_dir_, file_name);
  if (!resolved) {
    Logger::get()->warn("Rejected unsafe user data path: {}", file_name.string());
    return {};
  }
  return *resolved;
}

std::filesystem::path FileSystem::GetUserDataPath() {
  return pref_dir_;
}

std::filesystem::path FileSystem::GetBasePath(const std::filesystem::path& file_name) {
  auto resolved = ResolvePathUnderDirectory(base_dir_, file_name);
  if (!resolved) {
    Logger::get()->warn("Rejected unsafe base path: {}", file_name.string());
    return {};
  }
  return *resolved;
}
}  // namespace aim
