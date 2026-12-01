#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "absl/cleanup/cleanup.h"
#include "absl/strings/numbers.h"
#include "aim/common/http.h"
#include "aim/common/log.h"

#pragma comment(lib, "winhttp.lib")

namespace aim {
namespace {

constexpr size_t kReadChunkBytes = 64 * 1024;
constexpr int kResolveTimeoutMs = static_cast<int>(kHttpConnectTimeoutSeconds * 1000);
constexpr int kConnectTimeoutMs = static_cast<int>(kHttpConnectTimeoutSeconds * 1000);
constexpr int kSendTimeoutMs = 30 * 1000;
constexpr int kReceiveTimeoutMs = static_cast<int>(kHttpRequestTimeoutSeconds * 1000);

// Helper to convert UTF-8 std::string to UTF-16 std::wstring for WinHTTP APIs.
std::wstring Utf8ToWstring(const std::string& str) {
  if (str.empty()) return std::wstring();
  int size_needed = MultiByteToWideChar(
      CP_UTF8, MB_ERR_INVALID_CHARS, str.c_str(), static_cast<int>(str.size()), nullptr, 0);
  if (size_needed <= 0) return std::wstring();
  std::wstring wstr(size_needed, 0);
  int written = MultiByteToWideChar(CP_UTF8,
                                    MB_ERR_INVALID_CHARS,
                                    str.c_str(),
                                    static_cast<int>(str.size()),
                                    &wstr[0],
                                    size_needed);
  if (written <= 0) return std::wstring();
  return wstr;
}

// Helper to convert UTF-16 std::wstring to UTF-8 std::string.
std::string WstringToUtf8(const std::wstring& wstr) {
  if (wstr.empty()) return std::string();
  int size_needed = WideCharToMultiByte(
      CP_UTF8, 0, wstr.c_str(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);
  if (size_needed <= 0) return std::string();
  std::string str(size_needed, 0);
  int written = WideCharToMultiByte(CP_UTF8,
                                    0,
                                    wstr.c_str(),
                                    static_cast<int>(wstr.size()),
                                    &str[0],
                                    size_needed,
                                    nullptr,
                                    nullptr);
  if (written <= 0) return std::string();
  return str;
}

std::optional<std::string> QueryHeaderString(HINTERNET hRequest, DWORD query_flags) {
  DWORD size_bytes = 0;
  if (!WinHttpQueryHeaders(hRequest,
                           query_flags,
                           WINHTTP_HEADER_NAME_BY_INDEX,
                           WINHTTP_NO_OUTPUT_BUFFER,
                           &size_bytes,
                           WINHTTP_NO_HEADER_INDEX) &&
      GetLastError() == ERROR_INSUFFICIENT_BUFFER && size_bytes > 0) {
    std::wstring wstr(size_bytes / sizeof(wchar_t), L'\0');
    if (WinHttpQueryHeaders(hRequest,
                            query_flags,
                            WINHTTP_HEADER_NAME_BY_INDEX,
                            wstr.data(),
                            &size_bytes,
                            WINHTTP_NO_HEADER_INDEX)) {
      wstr.resize(size_bytes / sizeof(wchar_t));
      while (!wstr.empty() && wstr.back() == L'\0') {
        wstr.pop_back();
      }
      return WstringToUtf8(wstr);
    }
  }
  return std::nullopt;
}

// Global WinHTTP session handle shared across threads.
HINTERNET g_winhttp_session = nullptr;

}  // namespace

bool DownloadFile(const std::string& url,
                  const std::vector<HttpHeader>& headers,
                  FileDownload* download) {
  if (download == nullptr) {
    return false;
  }
  *download = FileDownload{};

  if (!IsValidDownloadUrl(url)) {
    Logger::get()->warn("Refusing to download from invalid URL");
    return false;
  }

  std::wstring wurl = Utf8ToWstring(url);
  if (wurl.empty()) {
    return false;
  }

  URL_COMPONENTS url_comp = {};
  url_comp.dwStructSize = sizeof(url_comp);
  url_comp.lpszHostName = nullptr;
  url_comp.dwHostNameLength = static_cast<DWORD>(-1);
  url_comp.lpszUrlPath = nullptr;
  url_comp.dwUrlPathLength = static_cast<DWORD>(-1);
  url_comp.lpszExtraInfo = nullptr;
  url_comp.dwExtraInfoLength = static_cast<DWORD>(-1);

  if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.length()), 0, &url_comp)) {
    return false;
  }
  if (url_comp.nScheme != INTERNET_SCHEME_HTTPS && url_comp.nScheme != INTERNET_SCHEME_HTTP) {
    Logger::get()->warn("Refusing to download from unsupported URL scheme");
    return false;
  }
  if (url_comp.lpszHostName == nullptr || url_comp.dwHostNameLength == 0) {
    return false;
  }

  std::wstring host_name(url_comp.lpszHostName, url_comp.dwHostNameLength);
  std::wstring url_path;
  if (url_comp.lpszUrlPath != nullptr && url_comp.dwUrlPathLength > 0) {
    url_path.assign(url_comp.lpszUrlPath, url_comp.dwUrlPathLength);
  }
  if (url_comp.lpszExtraInfo != nullptr && url_comp.dwExtraInfoLength > 0) {
    url_path.append(url_comp.lpszExtraInfo, url_comp.dwExtraInfoLength);
  }

  HINTERNET hSession = WinHttpOpen(L"WinHTTP-Downloader/1.0",
                                   WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                   WINHTTP_NO_PROXY_NAME,
                                   WINHTTP_NO_PROXY_BYPASS,
                                   0);
  if (!hSession) {
    return false;
  }
  auto session_cleanup = absl::MakeCleanup([=]() { WinHttpCloseHandle(hSession); });

  WinHttpSetTimeouts(
      hSession, kResolveTimeoutMs, kConnectTimeoutMs, kSendTimeoutMs, kReceiveTimeoutMs);

  HINTERNET hConnect = WinHttpConnect(hSession, host_name.c_str(), url_comp.nPort, 0);
  if (!hConnect) {
    return false;
  }
  auto connect_cleanup = absl::MakeCleanup([=]() { WinHttpCloseHandle(hConnect); });

  DWORD requestFlags = (url_comp.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
  HINTERNET hRequest = WinHttpOpenRequest(hConnect,
                                          L"GET",
                                          url_path.empty() ? L"/" : url_path.c_str(),
                                          NULL,
                                          WINHTTP_NO_REFERER,
                                          WINHTTP_DEFAULT_ACCEPT_TYPES,
                                          requestFlags);

  if (!hRequest) {
    return false;
  }
  auto request_cleanup = absl::MakeCleanup([=]() { WinHttpCloseHandle(hRequest); });

  DWORD max_redirects = static_cast<DWORD>(kHttpMaxRedirects);
  WinHttpSetOption(
      hRequest, WINHTTP_OPTION_MAX_HTTP_AUTOMATIC_REDIRECTS, &max_redirects, sizeof(max_redirects));
  if (url_comp.nScheme == INTERNET_SCHEME_HTTPS) {
    DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(
        hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));
  }

  // Add headers individually or in bulk to the request handle
  for (const auto& header : headers) {
    std::wstring wheader = Utf8ToWstring(header.GetHeader());
    if (wheader.empty() ||
        !WinHttpAddRequestHeaders(hRequest,
                                  wheader.c_str(),
                                  static_cast<DWORD>(wheader.length()),
                                  WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE)) {
      return false;
    }
  }

  if (!WinHttpSendRequest(
          hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
    return false;
  }

  if (!WinHttpReceiveResponse(hRequest, NULL)) {
    return false;
  }

  // Check for HTTP 200 OK
  DWORD statusCode = 0;
  DWORD statusCodeSize = sizeof(statusCode);
  if (!WinHttpQueryHeaders(hRequest,
                           WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                           WINHTTP_HEADER_NAME_BY_INDEX,
                           &statusCode,
                           &statusCodeSize,
                           WINHTTP_NO_HEADER_INDEX)) {
    Logger::get()->warn("Failed to query status code for url: {}", url);
    return false;
  }

  if (statusCode == 304) {
    download->content_unchanged = true;
    return true;
  }

  if (statusCode != 200) {
    Logger::get()->warn("Unable to download file url: {}, http_code={}", url, statusCode);
    return false;
  }

  // Query ETag header if available
  if (auto etag = QueryHeaderString(hRequest, WINHTTP_QUERY_ETAG)) {
    download->etag = std::move(*etag);
  }

  // Validate and cap Content-Length before allocating memory.
  if (auto content_length_str = QueryHeaderString(hRequest, WINHTTP_QUERY_CONTENT_LENGTH)) {
    uint64_t content_length = 0;
    if (absl::SimpleAtoi(*content_length_str, &content_length)) {
      auto maybe_reserve = ComputeSafeDownloadReserveSize(content_length);
      if (!maybe_reserve) {
        Logger::get()->warn("Refusing download from {} with Content-Length {} exceeding limit {}",
                            url,
                            content_length,
                            kMaxHttpDownloadBytes);
        return false;
      }
      download->content.reserve(*maybe_reserve);
    }
  }

  std::vector<char> chunk_buffer(kReadChunkBytes);
  while (true) {
    DWORD bytesAvailable = 0;
    if (!WinHttpQueryDataAvailable(hRequest, &bytesAvailable)) {
      download->content.clear();
      return false;
    }
    if (bytesAvailable == 0) {
      break;
    }

    DWORD to_read = static_cast<DWORD>(std::min<size_t>(bytesAvailable, chunk_buffer.size()));
    DWORD bytesRead = 0;
    if (!WinHttpReadData(hRequest, chunk_buffer.data(), to_read, &bytesRead)) {
      download->content.clear();
      return false;
    }

    if (!AppendDownloadChunk(&download->content, chunk_buffer.data(), bytesRead)) {
      Logger::get()->warn(
          "Aborting download from {}: response size exceeded limit {}", url, kMaxHttpDownloadBytes);
      return false;
    }
  }

  return true;
}

void GlobalInitializeHttp() {
  // if (g_winhttp_session == nullptr) {
  //   g_winhttp_session = WinHttpOpen(L"FpsAimForge",
  //                                   WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
  //                                   WINHTTP_NO_PROXY_NAME,
  //                                   WINHTTP_NO_PROXY_BYPASS,
  //                                   0);
  // }
}

void GlobalCleanupHttp() {
  // if (g_winhttp_session) {
  //   WinHttpCloseHandle(g_winhttp_session);
  //   g_winhttp_session = nullptr;
  // }
}

}  // namespace aim
