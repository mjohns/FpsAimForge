#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "google/protobuf/message.h"

namespace aim {

// Non-throwing filesystem helpers that return false / empty on any filesystem error.
bool PathExists(const std::filesystem::path& path);
bool PathIsDirectory(const std::filesystem::path& path);
bool PathIsRegularFile(const std::filesystem::path& path);
std::optional<std::filesystem::file_time_type> GetLastWriteTime(const std::filesystem::path& path);
std::string PathToUtf8(const std::filesystem::path& path);
std::vector<std::filesystem::path> ListFilesInDirectory(const std::filesystem::path& dir);
bool RemoveFile(const std::filesystem::path& path);

// Returns true if |name| is a single safe filename component with no path separators, traversal
// segments, drive specifiers, control characters, or Windows-invalid/reserved names.
bool IsSafeFileName(std::string_view name);

// Resolves |relative_path| under |base_dir|, rejecting absolute/rooted paths, '..' traversal, or
// any normalized result outside |base_dir|.
std::optional<std::filesystem::path> ResolvePathUnderDirectory(
    const std::filesystem::path& base_dir, const std::filesystem::path& relative_path);

// Validates |filename| with IsSafeFileName() and resolves it directly under |base_dir|.
std::optional<std::filesystem::path> ResolveFileUnderDirectory(
    const std::filesystem::path& base_dir, std::string_view filename);

std::optional<std::string> ReadFileContentAsString(const std::filesystem::path& path);

bool WriteStringToFile(const std::filesystem::path& path, const std::string& content);

std::string MessageToJson(const google::protobuf::Message& message);
bool WriteJsonMessageToFile(const std::filesystem::path& path,
                            const google::protobuf::Message& message);
bool WriteBinaryMessageToFile(const std::filesystem::path& path,
                              const google::protobuf::Message& message);

bool JsonToMessage(const std::string& json, google::protobuf::Message* message);
bool ReadJsonMessageFromFile(const std::filesystem::path& path, google::protobuf::Message* message);
bool ReadBinaryMessageFromFile(const std::filesystem::path& path,
                               google::protobuf::Message* message);

std::optional<std::filesystem::file_time_type> GetMostRecentUpdateTime(
    const std::filesystem::path& base_dir);

std::optional<std::filesystem::file_time_type> GetMostRecentUpdateTime(
    const std::vector<std::filesystem::path>& dirs);

std::optional<std::filesystem::file_time_type> GetMostRecentUpdateTime(
    const std::filesystem::path& dir1, const std::filesystem::path& dir2);

// Validates and normalizes |path| for opening/selecting in the OS file explorer.
// Rejects non-existent paths, control characters, quotes, and paths without a filename.
std::optional<std::filesystem::path> ValidateExplorerFilePath(const std::filesystem::path& path);

// Validates and normalizes |path| for opening a directory in the OS file explorer.
// Rejects non-directory paths, control characters, and non-absolute normalized paths.
std::optional<std::filesystem::path> ValidateExplorerFolderPath(const std::filesystem::path& path);

bool OpenFileInExplorer(const std::filesystem::path& path);
bool OpenFolderInExplorer(const std::filesystem::path& path);

void MoveFileToTrash(const std::filesystem::path& path);

bool CreateDirectories(const std::filesystem::path& path);

}  // namespace aim
