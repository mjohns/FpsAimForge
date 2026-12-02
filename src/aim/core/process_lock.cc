#include "process_lock.h"

#ifdef _WIN32
// clang-format off
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// clang-format on
#else
#include <fcntl.h>
#include <limits.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#endif

#ifdef __APPLE__
#include <libproc.h>
#endif

#include <filesystem>
#include <format>
#include <iterator>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include "absl/strings/ascii.h"
#include "absl/strings/numbers.h"
#include "aim/common/files.h"
#include "aim/common/log.h"
#include "aim/common/simple_types.h"
#include "aim/core/file_system.h"

namespace aim {
namespace {

std::optional<i64> ParsePidFromContent(std::string_view content) {
  std::string_view trimmed = absl::StripAsciiWhitespace(content);
  i64 existing_pid = 0;
  if (absl::SimpleAtoi(trimmed, &existing_pid) && existing_pid > 0) {
    return existing_pid;
  }
  return std::nullopt;
}

#ifdef _WIN32
// Lock a 1-byte sentinel region past the PID text so another instance can still read the PID
// written at offset 0 when LockFileEx reports ERROR_LOCK_VIOLATION.
constexpr DWORD kLockByteOffset = 4096;

bool IsSafeRegularDiskHandle(HANDLE handle) {
  if (GetFileType(handle) != FILE_TYPE_DISK) {
    return false;
  }
  BY_HANDLE_FILE_INFORMATION file_info{};
  if (!GetFileInformationByHandle(handle, &file_info)) {
    return false;
  }
  constexpr DWORD kDisallowedAttrs = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY;
  return (file_info.dwFileAttributes & kDisallowedAttrs) == 0;
}

std::optional<i64> ReadPidFromHandle(HANDLE handle) {
  LARGE_INTEGER zero{};
  if (!SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN)) {
    return std::nullopt;
  }
  char buffer[64]{};
  DWORD bytes_read = 0;
  if (!ReadFile(handle, buffer, sizeof(buffer) - 1, &bytes_read, nullptr) || bytes_read == 0) {
    return std::nullopt;
  }
  return ParsePidFromContent(std::string_view(buffer, bytes_read));
}

std::optional<i64> ReadPidFromPathReadOnly(const std::filesystem::path& path) {
  HANDLE handle = CreateFileW(path.c_str(),
                              GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr,
                              OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
                              nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    return std::nullopt;
  }
  std::optional<i64> existing_pid;
  if (IsSafeRegularDiskHandle(handle)) {
    existing_pid = ReadPidFromHandle(handle);
  }
  CloseHandle(handle);
  return existing_pid;
}

void WritePidToHandle(HANDLE handle, i64 pid) {
  std::string pid_str = std::format("{}\n", pid);
  LARGE_INTEGER zero{};
  if (!SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN)) {
    return;
  }
  DWORD bytes_written = 0;
  if (!WriteFile(
          handle, pid_str.data(), static_cast<DWORD>(pid_str.size()), &bytes_written, nullptr)) {
    return;
  }
  SetEndOfFile(handle);
  FlushFileBuffers(handle);
}
#else
std::optional<i64> ReadPidFromFd(int fd) {
  char buffer[64]{};
  ssize_t bytes_read = -1;
  do {
    bytes_read = pread(fd, buffer, sizeof(buffer) - 1, 0);
  } while (bytes_read == -1 && errno == EINTR);
  if (bytes_read <= 0) {
    return std::nullopt;
  }
  return ParsePidFromContent(std::string_view(buffer, static_cast<size_t>(bytes_read)));
}

void WritePidToFd(int fd, i64 pid) {
  std::string pid_str = std::format("{}\n", pid);
  if (ftruncate(fd, 0) != 0) {
    return;
  }
  size_t total_written = 0;
  while (total_written < pid_str.size()) {
    ssize_t n = pwrite(fd,
                       pid_str.data() + total_written,
                       pid_str.size() - total_written,
                       static_cast<off_t>(total_written));
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      return;
    }
    total_written += static_cast<size_t>(n);
  }
}
#endif

class ProcessLockImpl : public ProcessLock {
 public:
  explicit ProcessLockImpl(std::filesystem::path lock_file_path)
      : pid_(GetPid()), lock_file_path_(std::move(lock_file_path)) {}

  ~ProcessLockImpl() override {
    ReleaseLockFile();
  }

  // Returns an existing process ID that holds the lock (or 0 if the lock is held/unavailable and
  // the PID could not be determined), or empty if this process has successfully acquired the lock.
  std::optional<i64> CreateLockFile() override {
#ifdef _WIN32
    if (lock_handle_ != INVALID_HANDLE_VALUE) {
      return std::nullopt;
    }
    if (lock_file_path_.empty()) {
      Logger::get()->error("Process lock file path is empty");
      return 0;
    }
    if (lock_file_path_.has_parent_path()) {
      CreateDirectories(lock_file_path_.parent_path());
    }

    HANDLE handle = CreateFileW(lock_file_path_.c_str(),
                                GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE,
                                nullptr,
                                OPEN_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
                                nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
      DWORD err = GetLastError();
      Logger::get()->warn("Unable to open process lock file: error {}", err);
      return ReadPidFromPathReadOnly(lock_file_path_).value_or(0);
    }

    if (!IsSafeRegularDiskHandle(handle)) {
      Logger::get()->error("Refusing to use unsafe process lock file");
      CloseHandle(handle);
      return 0;
    }

    OVERLAPPED overlapped{};
    overlapped.Offset = kLockByteOffset;
    overlapped.OffsetHigh = 0;
    if (!LockFileEx(
            handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &overlapped)) {
      DWORD err = GetLastError();
      std::optional<i64> existing_pid = ReadPidFromHandle(handle);
      CloseHandle(handle);
      if (err != ERROR_LOCK_VIOLATION) {
        Logger::get()->warn("Failed to acquire process lock: error {}", err);
      }
      return existing_pid.value_or(0);
    }

    WritePidToHandle(handle, pid_);
    lock_handle_ = handle;
    return std::nullopt;
#else
    if (lock_fd_ >= 0) {
      return std::nullopt;
    }
    if (lock_file_path_.empty()) {
      Logger::get()->error("Process lock file path is empty");
      return 0;
    }
    if (lock_file_path_.has_parent_path()) {
      CreateDirectories(lock_file_path_.parent_path());
    }

    int fd = open(lock_file_path_.c_str(), O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
      Logger::get()->warn("Unable to open process lock file: errno {}", errno);
      return 0;
    }

    struct stat st{};
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
      Logger::get()->error("Refusing to use non-regular process lock file");
      close(fd);
      return 0;
    }

    int lock_res = -1;
    do {
      lock_res = flock(fd, LOCK_EX | LOCK_NB);
    } while (lock_res == -1 && errno == EINTR);

    if (lock_res != 0) {
      int err = errno;
      std::optional<i64> existing_pid = ReadPidFromFd(fd);
      close(fd);
      bool log_error = err != EWOULDBLOCK;
#if EAGAIN != EWOULDBLOCK
      log_error = is_err != EWOULDBLOCK && err != EAGAIN;
#endif
      if (log_error) {
        Logger::get()->warn("Failed to acquire process lock: errno {}", err);
      }
      return existing_pid.value_or(0);
    }

    WritePidToFd(fd, pid_);
    lock_fd_ = fd;
    return std::nullopt;
#endif
  }

  void ReleaseLockFile() override {
#ifdef _WIN32
    if (lock_handle_ == INVALID_HANDLE_VALUE) {
      return;
    }
    LARGE_INTEGER zero{};
    if (SetFilePointerEx(lock_handle_, zero, nullptr, FILE_BEGIN)) {
      SetEndOfFile(lock_handle_);
    }
    OVERLAPPED overlapped{};
    overlapped.Offset = kLockByteOffset;
    overlapped.OffsetHigh = 0;
    UnlockFileEx(lock_handle_, 0, 1, 0, &overlapped);
    CloseHandle(lock_handle_);
    lock_handle_ = INVALID_HANDLE_VALUE;
#else
    if (lock_fd_ < 0) {
      return;
    }
    if (ftruncate(lock_fd_, 0) != 0) {
      // Best-effort clear before releasing the lock.
    }
    (void)flock(lock_fd_, LOCK_UN);
    close(lock_fd_);
    lock_fd_ = -1;
#endif
  }

 private:
  i64 pid_;
  std::filesystem::path lock_file_path_;
#ifdef _WIN32
  HANDLE lock_handle_ = INVALID_HANDLE_VALUE;
#else
  int lock_fd_ = -1;
#endif
};

}  // namespace

std::unique_ptr<ProcessLock> CreateProcessLock() {
  FileSystem fs;
  return CreateProcessLock(fs.GetUserDataPath("aimforge_pid_lock.txt"));
}

std::unique_ptr<ProcessLock> CreateProcessLock(const std::filesystem::path& lock_file_path) {
  return std::make_unique<ProcessLockImpl>(lock_file_path);
}

i64 GetPid() {
#ifdef _WIN32
  return GetCurrentProcessId();
#else
  return getpid();
#endif
}

std::string GetProcessNameFromPid(i64 pid) {
  if (pid <= 0) {
    return "Unknown";
  }
#ifdef _WIN32
  if (pid > (std::numeric_limits<DWORD>::max)()) {
    return "Unknown";
  }
  HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
  if (hProcess != NULL) {
    wchar_t image_path[MAX_PATH * 2];
    DWORD size = static_cast<DWORD>(std::size(image_path));
    bool ok = QueryFullProcessImageNameW(hProcess, 0, image_path, &size) != 0;
    CloseHandle(hProcess);
    if (ok && size > 0) {
      std::filesystem::path p(std::wstring_view(image_path, size));
      auto u8 = p.filename().u8string();
      return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
    }
  }
  return "Unknown";
#elif __APPLE__
  if (pid > std::numeric_limits<int>::max()) {
    return "Unknown";
  }
  char pathBuffer[PROC_PIDPATHINFO_MAXSIZE]{};

  // proc_name retrieves the name of the process for the given PID
  // It populates the buffer and returns the length of the string
  int result = proc_name(static_cast<int>(pid), pathBuffer, sizeof(pathBuffer));

  if (result > 0) {
    pathBuffer[sizeof(pathBuffer) - 1] = '\0';
    return std::string(pathBuffer);
  }
  return "Unknown";
#else
  char path[PATH_MAX];
  char dest[PATH_MAX];
  // Construct path to the 'exe' link
  snprintf(path, sizeof(path), "/proc/%lld/exe", static_cast<long long>(pid));

  // Read where the symbolic link points
  ssize_t bytes = readlink(path, dest, sizeof(dest) - 1);
  if (bytes > 0) {
    dest[bytes] = '\0';
    std::string full_path(dest, static_cast<size_t>(bytes));
    constexpr std::string_view kDeletedSuffix = " (deleted)";
    if (full_path.ends_with(kDeletedSuffix)) {
      full_path.resize(full_path.size() - kDeletedSuffix.size());
    }
    // Return only the filename, not the full path
    size_t last_slash = full_path.find_last_of('/');
    return (last_slash == std::string::npos) ? full_path : full_path.substr(last_slash + 1);
  }
  return "Unknown";
#endif
}

}  // namespace aim
