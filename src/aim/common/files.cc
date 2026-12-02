#include "files.h"

#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <type_traits>

#include "absl/strings/match.h"
#include "aim/common/log.h"
#include "aim/common/system.h"
#include "google/protobuf/json/json.h"
#include "google/protobuf/util/json_util.h"

namespace aim {
namespace {

bool IsWindowsReservedDeviceName(std::string_view stem) {
  static constexpr std::array<std::string_view, 22> kReservedNames = {
      "CON",  "PRN",  "AUX",  "NUL",  "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7",
      "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9",
  };
  for (std::string_view reserved : kReservedNames) {
    if (absl::EqualsIgnoreCase(stem, reserved)) {
      return true;
    }
  }
  return false;
}

std::filesystem::path NormalizeDirectoryPath(const std::filesystem::path& dir) {
  std::filesystem::path norm = dir.lexically_normal();
  while (!norm.empty() && !norm.has_filename() && norm != norm.root_path()) {
    norm = norm.parent_path();
  }
  return norm;
}

}  // namespace

bool PathExists(const std::filesystem::path& path) {
  std::error_code ec;
  return std::filesystem::exists(path, ec) && !ec;
}

bool PathIsDirectory(const std::filesystem::path& path) {
  std::error_code ec;
  return std::filesystem::is_directory(path, ec) && !ec;
}

bool PathIsRegularFile(const std::filesystem::path& path) {
  std::error_code ec;
  return std::filesystem::is_regular_file(path, ec) && !ec;
}

std::optional<std::filesystem::file_time_type> GetLastWriteTime(const std::filesystem::path& path) {
  std::error_code ec;
  auto time = std::filesystem::last_write_time(path, ec);
  if (ec) {
    return std::nullopt;
  }
  return time;
}

std::string PathToUtf8(const std::filesystem::path& path) {
  auto u8 = path.u8string();
  return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::vector<std::filesystem::path> ListFilesInDirectory(const std::filesystem::path& dir) {
  std::vector<std::filesystem::path> files;
  if (!PathIsDirectory(dir)) {
    return files;
  }
  std::error_code ec;
  std::filesystem::directory_iterator it(dir, ec);
  if (ec) {
    return files;
  }
  for (std::filesystem::directory_iterator end; it != end; it.increment(ec)) {
    if (ec) {
      break;
    }
    std::error_code entry_ec;
    if (it->is_regular_file(entry_ec) && !entry_ec) {
      files.push_back(it->path());
    }
  }
  return files;
}

bool RemoveFile(const std::filesystem::path& path) {
  std::error_code ec;
  return std::filesystem::remove(path, ec) && !ec;
}

bool IsSafeFileName(std::string_view name) {
  if (name.empty() || name == "." || name == "..") {
    return false;
  }
  if (name.back() == ' ' || name.back() == '.') {
    return false;
  }
  for (unsigned char c : name) {
    if (c < 0x20 || c == 0x7f) {
      return false;
    }
    switch (c) {
      case '/':
      case '\\':
      case ':':
      case '*':
      case '?':
      case '"':
      case '<':
      case '>':
      case '|':
        return false;
      default:
        break;
    }
  }

  // Reject Windows reserved device names (e.g. "CON", "NUL", "COM1.json").
  size_t dot_pos = name.find('.');
  std::string_view stem = (dot_pos == std::string_view::npos) ? name : name.substr(0, dot_pos);
  if (IsWindowsReservedDeviceName(stem)) {
    return false;
  }

  std::filesystem::path path(
      std::u8string_view(reinterpret_cast<const char8_t*>(name.data()), name.size()));
  if (path.is_absolute() || path.has_root_path() || path.has_root_name() ||
      path.has_parent_path() || path.filename() != path) {
    return false;
  }
  return true;
}

std::optional<std::filesystem::path> ResolvePathUnderDirectory(
    const std::filesystem::path& base_dir, const std::filesystem::path& relative_path) {
  if (base_dir.empty() || relative_path.empty()) {
    return std::nullopt;
  }
  if (relative_path.is_absolute() || relative_path.has_root_path() ||
      relative_path.has_root_name()) {
    return std::nullopt;
  }

  for (const auto& part : relative_path) {
    if (part == "..") {
      return std::nullopt;
    }
    auto u8 = part.u8string();
    for (char8_t ch : u8) {
      unsigned char c = static_cast<unsigned char>(ch);
      if (c < 0x20 || c == 0x7f || c == ':') {
        return std::nullopt;
      }
    }
  }

  std::filesystem::path norm_base = NormalizeDirectoryPath(base_dir);
  if (norm_base.empty()) {
    return std::nullopt;
  }

  std::filesystem::path candidate = NormalizeDirectoryPath(norm_base / relative_path);
  std::filesystem::path rel = candidate.lexically_relative(norm_base);
  if (rel.empty() || rel == "." || rel.is_absolute()) {
    return std::nullopt;
  }
  if (*rel.begin() == "..") {
    return std::nullopt;
  }
  return candidate;
}

std::optional<std::filesystem::path> ResolveFileUnderDirectory(
    const std::filesystem::path& base_dir, std::string_view filename) {
  if (!IsSafeFileName(filename)) {
    return std::nullopt;
  }
  std::filesystem::path rel_path(
      std::u8string_view(reinterpret_cast<const char8_t*>(filename.data()), filename.size()));
  return ResolvePathUnderDirectory(base_dir, rel_path);
}

std::optional<std::string> ReadFileContentAsString(const std::filesystem::path& path) {
  if (!PathExists(path)) {
    return {};
  }
  std::ifstream file(path, std::ios::binary);
  if (!file.is_open()) {
    return {};
  }
  std::string content =
      std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
  file.close();
  return content;
}

bool WriteStringToFile(const std::filesystem::path& path, const std::string& content) {
  std::ofstream outfile(path);
  if (!outfile.is_open()) {
    Logger::get()->warn("Unable to write content to file: {}", path.string());
    return false;
  }
  outfile << content << std::endl;
  outfile.close();
  if (outfile.fail()) {
    Logger::get()->warn("Failed while writing content to file: {}", path.string());
    return false;
  }
  return true;
}

std::string MessageToJson(const google::protobuf::Message& message) {
  std::string json_string;
  google::protobuf::json::PrintOptions opts;
  opts.add_whitespace = true;
  opts.unquote_int64_if_possible = true;
  auto status = google::protobuf::util::MessageToJsonString(message, &json_string, opts);
  if (!status.ok()) {
    Logger::get()->error("Unable to serialize message to json: {}", status.message());
    return "";
  }
  return json_string;
}

bool WriteJsonMessageToFile(const std::filesystem::path& path,
                            const google::protobuf::Message& message) {
  std::string json_string;
  google::protobuf::json::PrintOptions opts;
  opts.add_whitespace = true;
  opts.unquote_int64_if_possible = true;
  auto status = google::protobuf::util::MessageToJsonString(message, &json_string, opts);
  if (!status.ok()) {
    Logger::get()->error(
        "Unable to serialize message to json for {}: {}", path.string(), status.message());
    return false;
  }
  return WriteStringToFile(path, json_string);
}

bool WriteBinaryMessageToFile(const std::filesystem::path& path,
                              const google::protobuf::Message& message) {
  std::ofstream outfile(path, std::ios::out | std::ios::trunc | std::ios::binary);
  if (!outfile.is_open()) {
    Logger::get()->warn("Unable to open file for writing: {}", path.string());
    return false;
  }
  if (!message.SerializeToOstream(&outfile)) {
    Logger::get()->warn("Unable to write content to file: {}", path.string());
    return false;
  }

  return true;
}

bool JsonToMessage(const std::string& json, google::protobuf::Message* message) {
  google::protobuf::json::ParseOptions opts;
  opts.ignore_unknown_fields = true;
  opts.case_insensitive_enum_parsing = true;
  auto status = google::protobuf::util::JsonStringToMessage(json, message, opts);
  if (!status.ok()) {
    Logger::get()->warn("Unable to parse proto json ({}): {}", status.message(), json);
  }
  return status.ok();
}

bool ReadJsonMessageFromFile(const std::filesystem::path& path,
                             google::protobuf::Message* message) {
  auto maybe_content = ReadFileContentAsString(path);
  if (!maybe_content.has_value()) {
    Logger::get()->warn("Unable to read proto json: {}", path.string());
    return false;
  }
  return JsonToMessage(*maybe_content, message);
}

bool ReadBinaryMessageFromFile(const std::filesystem::path& path,
                               google::protobuf::Message* message) {
  if (!PathExists(path)) {
    return false;
  }
  std::ifstream file(path, std::ios::in | std::ios::binary);
  if (!file.is_open()) {
    return false;
  }
  if (!message->ParseFromIstream(&file)) {
    return false;
  }
  file.close();
  return true;
}

std::optional<std::filesystem::file_time_type> GetMostRecentUpdateTime(
    const std::filesystem::path& base_dir) {
  if (!PathIsDirectory(base_dir)) {
    return {};
  }
  std::optional<std::filesystem::file_time_type> most_recent_update_time;
  std::error_code ec;
  std::filesystem::recursive_directory_iterator it(
      base_dir, std::filesystem::directory_options::skip_permission_denied, ec);
  if (ec) {
    return {};
  }
  for (std::filesystem::recursive_directory_iterator end; it != end; it.increment(ec)) {
    if (ec) {
      break;
    }
    const auto& entry = *it;
    std::error_code entry_ec;
    if (entry.is_regular_file(entry_ec) && !entry_ec) {
      auto update_time = GetLastWriteTime(entry.path());
      if (update_time &&
          (!most_recent_update_time.has_value() || *update_time > *most_recent_update_time)) {
        most_recent_update_time = *update_time;
      }
    }
  }
  return most_recent_update_time;
}

std::optional<std::filesystem::file_time_type> GetMostRecentUpdateTime(
    const std::vector<std::filesystem::path>& dirs) {
  std::optional<std::filesystem::file_time_type> last_update_time;
  for (const auto& dir : dirs) {
    auto this_update_time = GetMostRecentUpdateTime(dir);
    if (!this_update_time.has_value()) {
      continue;
    }
    bool is_more_recent = !last_update_time.has_value() || *this_update_time > *last_update_time;
    if (is_more_recent) {
      last_update_time = this_update_time;
    }
  }
  return last_update_time;
}

std::optional<std::filesystem::file_time_type> GetMostRecentUpdateTime(
    const std::filesystem::path& dir1, const std::filesystem::path& dir2) {
  std::vector<std::filesystem::path> dirs = {dir1, dir2};
  return GetMostRecentUpdateTime(dirs);
}

namespace {

bool HasControlCharacters(const std::filesystem::path& path) {
  using UnsignedChar = std::make_unsigned_t<std::filesystem::path::value_type>;
  for (auto ch : path.native()) {
    auto c = static_cast<UnsignedChar>(ch);
    if (c < 0x20 || c == 0x7f) {
      return true;
    }
  }
  return false;
}

bool HasQuoteOrControlCharacters(const std::filesystem::path& path) {
  using UnsignedChar = std::make_unsigned_t<std::filesystem::path::value_type>;
  for (auto ch : path.native()) {
    auto c = static_cast<UnsignedChar>(ch);
    if (c < 0x20 || c == 0x7f || c == '"') {
      return true;
    }
  }
  return false;
}

}  // namespace

std::optional<std::filesystem::path> ValidateExplorerFilePath(const std::filesystem::path& path) {
  if (path.empty() || HasQuoteOrControlCharacters(path)) {
    return std::nullopt;
  }
  std::error_code ec;
  std::filesystem::path abs_path = std::filesystem::absolute(path, ec);
  if (ec || abs_path.empty()) {
    return std::nullopt;
  }
  abs_path = abs_path.lexically_normal().make_preferred();
  if (abs_path.empty() || !abs_path.is_absolute() || HasQuoteOrControlCharacters(abs_path)) {
    return std::nullopt;
  }
  // Reject trailing separators / drive roots so Windows explorer "/select,\"...\"" cannot be
  // escaped by a trailing backslash.
  if (!abs_path.has_filename()) {
    return std::nullopt;
  }
  if (!PathExists(abs_path)) {
    return std::nullopt;
  }
  return abs_path;
}

std::optional<std::filesystem::path> ValidateExplorerFolderPath(const std::filesystem::path& path) {
  if (path.empty() || HasControlCharacters(path)) {
    return std::nullopt;
  }
  std::error_code ec;
  std::filesystem::path abs_path = std::filesystem::absolute(path, ec);
  if (ec || abs_path.empty()) {
    return std::nullopt;
  }
  abs_path = abs_path.lexically_normal().make_preferred();
  if (abs_path.empty() || !abs_path.is_absolute() || HasControlCharacters(abs_path)) {
    return std::nullopt;
  }
#ifndef _WIN32
  std::string path_str = abs_path.string();
  if (path_str.empty() || path_str[0] != '/') {
    return std::nullopt;
  }
#endif
  if (!PathIsDirectory(abs_path)) {
    return std::nullopt;
  }
  return abs_path;
}

bool OpenFileInExplorer(const std::filesystem::path& path) {
  auto validated = ValidateExplorerFilePath(path);
  if (!validated) {
    Logger::get()->warn("Refusing to open invalid file path in explorer");
    return false;
  }
#ifdef _WIN32
  std::wstring arguments = L"/select,\"" + validated->wstring() + L"\"";
  HINSTANCE result =
      ShellExecuteW(NULL, L"open", L"explorer.exe", arguments.c_str(), NULL, SW_SHOWNORMAL);
  return reinterpret_cast<INT_PTR>(result) > 32;
#else
  return false;
#endif
}

bool OpenFolderInExplorer(const std::filesystem::path& fs_path) {
  auto validated = ValidateExplorerFolderPath(fs_path);
  if (!validated) {
    Logger::get()->warn("Refusing to open invalid folder path in explorer");
    return false;
  }
#ifdef _WIN32
  HINSTANCE result = ShellExecuteW(NULL, L"explore", validated->c_str(), NULL, NULL, SW_SHOWNORMAL);
  return reinterpret_cast<INT_PTR>(result) > 32;
#elif __APPLE__
  return RunPosixSystemCommand("open", {validated->string()});
#else
  return RunPosixSystemCommand("xdg-open", {validated->string()});
#endif
}

void MoveFileToTrash(const std::filesystem::path& fs_path) {
  if (fs_path.empty()) {
    return;
  }
  std::error_code ec;
  std::filesystem::path abs_path = std::filesystem::absolute(fs_path, ec);
  if (ec || abs_path.empty()) {
    Logger::get()->warn("Unable to resolve path to move to trash");
    return;
  }
  abs_path = abs_path.lexically_normal();
  auto status = std::filesystem::symlink_status(abs_path, ec);
  if (ec || !std::filesystem::exists(status)) {
    return;
  }

#ifdef _WIN32
  std::wstring wpath = abs_path.make_preferred().wstring();
  if (wpath.find(L'\0') != std::wstring::npos) {
    Logger::get()->warn("Refusing to move path with NUL character to trash");
    return;
  }
  // Path must be double-null terminated for SHFileOperationW.
  wpath.push_back(L'\0');

  SHFILEOPSTRUCTW file_op = {};
  file_op.wFunc = FO_DELETE;
  file_op.pFrom = wpath.c_str();
  file_op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
  SHFileOperationW(&file_op);
#elif __APPLE__
  // TODO: Support actual trash on apple
  std::filesystem::remove(abs_path, ec);
#else
  if (!RunPosixSystemCommand("gio", {"trash", "--", abs_path.string()})) {
    // Fall back to just trying a real delete.
    std::filesystem::remove(abs_path, ec);
  }
#endif
}

bool CreateDirectories(const std::filesystem::path& path) {
  if (PathExists(path)) {
    // Already exists. No need to create.
    return true;
  }
  std::error_code ec;
  return std::filesystem::create_directories(path, ec) && !ec;
}

}  // namespace aim
