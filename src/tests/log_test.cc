#include "aim/common/log.h"

#include <atomic>
#include <memory>
#include <thread>
#include <vector>

#include "absl/cleanup/cleanup.h"
#include "gtest/gtest.h"
#include "spdlog/sinks/null_sink.h"

using namespace aim;

namespace {

std::shared_ptr<spdlog::logger> MakeNullLogger(const std::string& name) {
  auto sink = std::make_shared<spdlog::sinks::null_sink_mt>();
  return std::make_shared<spdlog::logger>(name, sink);
}

}  // namespace

TEST(LoggerTest, SetLoggerNullFallsBackToDefault) {
  auto restore = absl::MakeCleanup([]() { Logger::getInstance().ResetToDefault(); });

  auto default_logger = Logger::get();
  ASSERT_NE(default_logger, nullptr);

  auto custom = MakeNullLogger("custom_null");
  Logger::getInstance().SetLogger(custom);
  EXPECT_EQ(Logger::get(), custom);

  Logger::getInstance().SetLogger(nullptr);
  EXPECT_EQ(Logger::get(), default_logger);
}

TEST(LoggerTest, ConcurrentGetAndSetLoggerIsThreadSafe) {
  auto restore = absl::MakeCleanup([]() { Logger::getInstance().ResetToDefault(); });
  Logger::getInstance().SetLogger(MakeNullLogger("initial_null"));

  std::atomic<bool> stop{false};
  std::vector<std::thread> readers;
  for (int t = 0; t < 4; ++t) {
    readers.emplace_back([&stop]() {
      while (!stop.load(std::memory_order_relaxed)) {
        auto lg = Logger::get();
        ASSERT_NE(lg, nullptr);
        lg->info("concurrent log message");
      }
    });
  }

  for (int i = 0; i < 500; ++i) {
    Logger::getInstance().SetLogger(MakeNullLogger("swap_null"));
    if (i % 50 == 0) {
      Logger::getInstance().SetLogger(nullptr);
      Logger::getInstance().SetLogger(MakeNullLogger("swap_null_after_reset"));
    }
  }

  stop.store(true, std::memory_order_relaxed);
  for (auto& th : readers) {
    th.join();
  }
}
