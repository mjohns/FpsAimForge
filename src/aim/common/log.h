#pragma once

#include <memory>
#include <mutex>
#include <utility>

#include "spdlog/logger.h"
#include "spdlog/sinks/stdout_color_sinks.h"

namespace aim {

class Logger {
 public:
  static Logger& getInstance() {
    static Logger instance;
    return instance;
  }

  static std::shared_ptr<spdlog::logger> get() {
    return getInstance().logger();
  }

  std::shared_ptr<spdlog::logger> logger() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return logger_;
  }

  void SetLogger(std::shared_ptr<spdlog::logger> logger) {
    std::shared_ptr<spdlog::logger> old_logger;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      old_logger = std::move(logger_);
      logger_ = logger ? std::move(logger) : default_logger_;
    }
  }

  void ResetToDefault() {
    std::shared_ptr<spdlog::logger> old_logger;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      old_logger = std::move(logger_);
      logger_ = default_logger_;
    }
  }

  Logger(Logger const&) = delete;
  Logger& operator=(Logger const&) = delete;

 private:
  Logger() {
    default_logger_ = spdlog::stdout_color_mt("console");
    logger_ = default_logger_;
  }

  mutable std::mutex mutex_;
  std::shared_ptr<spdlog::logger> default_logger_;
  std::shared_ptr<spdlog::logger> logger_;
};

}  // namespace aim
