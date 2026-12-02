#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "aim/common/simple_types.h"

namespace aim {

i64 GetPid();
std::string GetProcessNameFromPid(i64 pid);

// Class to ensure that only one instance of the program is running and accessing/writing to the
// database.
class ProcessLock {
 public:
  virtual ~ProcessLock() {}

  // Returns an existing process ID that holds the lock (or 0 if the lock is held/unavailable and
  // the PID could not be determined), or empty if this process has successfully acquired the lock.
  virtual std::optional<i64> CreateLockFile() = 0;

  virtual void ReleaseLockFile() = 0;
};

std::unique_ptr<ProcessLock> CreateProcessLock();
std::unique_ptr<ProcessLock> CreateProcessLock(const std::filesystem::path& lock_file_path);

}  // namespace aim
