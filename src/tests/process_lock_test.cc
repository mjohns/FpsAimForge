#include "aim/core/process_lock.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <atomic>
#include <barrier>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "aim/common/files.h"
#include "gtest/gtest.h"

using namespace aim;

namespace {

std::filesystem::path MakeUniqueTempDir(const std::string& prefix) {
  auto dir = std::filesystem::temp_directory_path() / prefix;
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  return dir;
}

}  // namespace

TEST(ProcessLockTest, AcquiresBlocksSecondInstanceAndReleases) {
  auto dir = MakeUniqueTempDir("fpsaimforge_process_lock_basic_test");
  auto lock_path = dir / "aimforge_pid_lock.txt";

  auto lock1 = CreateProcessLock(lock_path);
  EXPECT_FALSE(lock1->CreateLockFile().has_value());

  // Re-acquiring on the same instance succeeds.
  EXPECT_FALSE(lock1->CreateLockFile().has_value());

  // A second lock instance must be blocked and observe the current process's PID.
  auto lock2 = CreateProcessLock(lock_path);
  auto existing_pid = lock2->CreateLockFile();
  ASSERT_TRUE(existing_pid.has_value());
  EXPECT_EQ(*existing_pid, GetPid());

  // Releasing lock1 allows lock2 to acquire.
  lock1->ReleaseLockFile();
  EXPECT_FALSE(lock2->CreateLockFile().has_value());

  // Destroying lock2 releases the lock so lock3 can acquire.
  lock2.reset();
  auto lock3 = CreateProcessLock(lock_path);
  EXPECT_FALSE(lock3->CreateLockFile().has_value());
  lock3.reset();

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(ProcessLockTest, StaleLockFileDoesNotBlockAcquisition) {
  auto dir = MakeUniqueTempDir("fpsaimforge_process_lock_stale_test");
  auto lock_path = dir / "aimforge_pid_lock.txt";

  // Simulate a stale lock file left behind by a crashed process with an arbitrary PID.
  ASSERT_TRUE(WriteStringToFile(lock_path, "999999"));

  auto lock = CreateProcessLock(lock_path);
  EXPECT_FALSE(lock->CreateLockFile().has_value());

  // A second instance should see our PID, not the stale PID.
  auto lock2 = CreateProcessLock(lock_path);
  auto existing_pid = lock2->CreateLockFile();
  ASSERT_TRUE(existing_pid.has_value());
  EXPECT_EQ(*existing_pid, GetPid());

  lock.reset();
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(ProcessLockTest, FailsClosedOnEmptyPathAndDirectory) {
  auto empty_lock = CreateProcessLock(std::filesystem::path{});
  auto empty_res = empty_lock->CreateLockFile();
  ASSERT_TRUE(empty_res.has_value());
  EXPECT_EQ(*empty_res, 0);
  EXPECT_NO_THROW(empty_lock->ReleaseLockFile());

  auto dir = MakeUniqueTempDir("fpsaimforge_process_lock_dir_test");
  auto dir_lock = CreateProcessLock(dir);
  auto dir_res = dir_lock->CreateLockFile();
  ASSERT_TRUE(dir_res.has_value());
  EXPECT_EQ(*dir_res, 0);
  EXPECT_NO_THROW(dir_lock->ReleaseLockFile());

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(ProcessLockTest, DoesNotFollowSymlink) {
  auto dir = MakeUniqueTempDir("fpsaimforge_process_lock_symlink_test");
  auto target_file = dir / "sentinel.txt";
  auto symlink_path = dir / "aimforge_pid_lock.txt";
  ASSERT_TRUE(WriteStringToFile(target_file, "important_data"));

  std::error_code ec;
#ifdef _WIN32
  bool created = CreateSymbolicLinkW(symlink_path.c_str(),
                                     target_file.c_str(),
                                     SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE) != 0;
  if (!created) {
    DWORD err = GetLastError();
    std::filesystem::remove_all(dir, ec);
    GTEST_SKIP() << "Symlink creation not permitted in this environment: error " << err;
  }
#else
  std::filesystem::create_symlink(target_file, symlink_path, ec);
  if (ec) {
    std::string msg = ec.message();
    std::filesystem::remove_all(dir, ec);
    GTEST_SKIP() << "Symlink creation not permitted in this environment: " << msg;
  }
#endif

  auto lock = CreateProcessLock(symlink_path);
  auto res = lock->CreateLockFile();
  ASSERT_TRUE(res.has_value());
  EXPECT_EQ(*res, 0);
  lock.reset();

  // The symlink target must remain completely untouched.
  auto content = ReadFileContentAsString(target_file);
  ASSERT_TRUE(content.has_value());
  EXPECT_NE(content->find("important_data"), std::string::npos);

  std::filesystem::remove_all(dir, ec);
}

TEST(ProcessLockTest, ConcurrentAcquisitionHasExactlyOneWinner) {
  auto dir = MakeUniqueTempDir("fpsaimforge_process_lock_race_test");
  auto lock_path = dir / "aimforge_pid_lock.txt";

  constexpr int kThreadCount = 12;
  std::barrier start_barrier(kThreadCount);
  std::barrier done_barrier(kThreadCount);
  std::atomic<int> winners{0};
  std::atomic<int> blocked{0};

  std::vector<std::thread> threads;
  threads.reserve(kThreadCount);
  for (int i = 0; i < kThreadCount; ++i) {
    threads.emplace_back([&]() {
      auto lock = CreateProcessLock(lock_path);
      start_barrier.arrive_and_wait();
      auto existing = lock->CreateLockFile();
      if (!existing.has_value()) {
        winners.fetch_add(1, std::memory_order_relaxed);
      } else {
        blocked.fetch_add(1, std::memory_order_relaxed);
      }
      // Keep the winning lock held until all threads have attempted acquisition.
      done_barrier.arrive_and_wait();
    });
  }
  for (auto& t : threads) {
    t.join();
  }

  EXPECT_EQ(winners.load(), 1);
  EXPECT_EQ(blocked.load(), kThreadCount - 1);

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(ProcessLockTest, GetProcessNameFromPidHandlesInvalidAndCurrentPid) {
  EXPECT_EQ(GetProcessNameFromPid(0), "Unknown");
  EXPECT_EQ(GetProcessNameFromPid(-1), "Unknown");

  std::string current_name = GetProcessNameFromPid(GetPid());
  EXPECT_FALSE(current_name.empty());
  EXPECT_NE(current_name, "Unknown");
  EXPECT_NE(current_name.find("FpsAimForgeTests"), std::string::npos);
}
