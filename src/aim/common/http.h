#pragma once

#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aim {

inline constexpr size_t kMaxHttpDownloadBytes = 100ULL * 1024ULL * 1024ULL;
inline constexpr size_t kMaxHttpPreReserveBytes = 4ULL * 1024ULL * 1024ULL;
inline constexpr long kHttpConnectTimeoutSeconds = 15L;
inline constexpr long kHttpRequestTimeoutSeconds = 60L;
inline constexpr long kHttpMaxRedirects = 5L;

struct FileDownload {
  std::string content;
  std::string etag;
  bool content_unchanged = false;
};

struct HttpHeader {
  std::string key;
  std::string value;

  std::string GetHeader() const {
    return std::format("{}: {}", key, value);
  }
};

inline const HttpHeader kGithubApiVersionHeader = {"X-GitHub-Api-Version", "2026-03-10"};

bool IsValidDownloadUrl(std::string_view url);
std::optional<size_t> ComputeSafeDownloadReserveSize(
    uint64_t content_length,
    size_t max_bytes = kMaxHttpDownloadBytes,
    size_t max_pre_reserve = kMaxHttpPreReserveBytes);
bool AppendDownloadChunk(std::string* content,
                         const char* data,
                         size_t chunk_size,
                         size_t max_bytes = kMaxHttpDownloadBytes);

bool DownloadFile(const std::string& url,
                  const std::vector<HttpHeader>& header,
                  FileDownload* download);

void GlobalInitializeHttp();
void GlobalCleanupHttp();

std::optional<std::string> ParseEtagFromHeader(const std::string& header);
std::string MakeEtagHeader(const std::string& etag);

}  // namespace aim
