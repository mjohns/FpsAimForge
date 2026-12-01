#include "http.h"

#include <algorithm>
#include <format>

#include "absl/strings/ascii.h"
#include "aim/common/system.h"

namespace aim {

namespace {

constexpr const std::string_view kEtagPrefix = "etag:";

std::string EscapeEtag(std::string etag) {
  etag = absl::StripAsciiWhitespace(etag);
  if (etag.contains('\"')) {
    return etag;
  }
  return std::format("\"{}\"", etag);
}

}  // namespace

bool IsValidDownloadUrl(std::string_view url) {
  return IsValidBrowserUrl(url);
}

std::optional<size_t> ComputeSafeDownloadReserveSize(uint64_t content_length,
                                                     size_t max_bytes,
                                                     size_t max_pre_reserve) {
  if (content_length > max_bytes) {
    return std::nullopt;
  }
  return std::min<size_t>(static_cast<size_t>(content_length), max_pre_reserve);
}

bool AppendDownloadChunk(std::string* content,
                         const char* data,
                         size_t chunk_size,
                         size_t max_bytes) {
  if (content == nullptr || (chunk_size > 0 && data == nullptr)) {
    return false;
  }
  if (content->size() > max_bytes || chunk_size > max_bytes - content->size()) {
    content->clear();
    return false;
  }
  if (chunk_size > 0) {
    content->append(data, chunk_size);
  }
  return true;
}

std::optional<std::string> ParseEtagFromHeader(const std::string& header) {
  std::string lower_header = absl::AsciiStrToLower(header);
  if (!lower_header.starts_with(kEtagPrefix)) {
    return {};
  }
  std::string etag = header.substr(kEtagPrefix.length(), header.length() - kEtagPrefix.length());
  std::string result(absl::StripAsciiWhitespace(etag));
  if (result.empty()) {
    return {};
  }
  return result;
}

std::string MakeEtagHeader(const std::string& etag) {
  return std::format("If-None-Match: {}", EscapeEtag(etag));
}

}  // namespace aim
