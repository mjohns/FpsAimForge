#include <curl/curl.h>

#include <limits>
#include <string>

#include "absl/cleanup/cleanup.h"
#include "absl/strings/match.h"
#include "aim/common/http.h"
#include "aim/common/log.h"

namespace aim {
namespace {

struct WriteCallbackState {
  std::string* content;
  size_t max_bytes = kMaxHttpDownloadBytes;
  bool limit_exceeded = false;
};

size_t WriteStringCallback(void* contents, size_t size, size_t nmemb, void* userp) {
  auto* state = static_cast<WriteCallbackState*>(userp);
  if (nmemb > 0 && size > std::numeric_limits<size_t>::max() / nmemb) {
    state->limit_exceeded = true;
    state->content->clear();
    return 0;
  }
  size_t total_size = size * nmemb;
  if (!AppendDownloadChunk(
          state->content, static_cast<const char*>(contents), total_size, state->max_bytes)) {
    state->limit_exceeded = true;
    return 0;
  }
  return total_size;
}

struct HeaderCallbackState {
  std::string* content;
  std::string* etag;
};

size_t HeaderCallback(char* buffer, size_t size, size_t nitems, void* userdata) {
  size_t total_size = size * nitems;
  std::string header(buffer, total_size);
  auto* state = static_cast<HeaderCallbackState*>(userdata);

  if (header.starts_with("HTTP/")) {
    // Reset body and ETag when starting a new response (e.g., after a redirect).
    state->content->clear();
    state->etag->clear();
    return total_size;
  }

  std::optional<std::string> maybe_etag = ParseEtagFromHeader(header);
  if (maybe_etag) {
    *state->etag = *maybe_etag;
  }
  return total_size;
}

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

  CURL* curl = curl_easy_init();
  if (!curl) {
    return false;
  }
  auto curl_cleanup = absl::MakeCleanup([=]() { curl_easy_cleanup(curl); });

  struct curl_slist* curl_headers = nullptr;
  auto headers_cleanup = absl::MakeCleanup([&]() {
    if (curl_headers != nullptr) {
      curl_slist_free_all(curl_headers);
    }
  });

  struct curl_slist* next = curl_slist_append(curl_headers, "User-Agent: FpsAimForge");
  if (!next) {
    return false;
  }
  curl_headers = next;
  for (const HttpHeader& header : headers) {
    next = curl_slist_append(curl_headers, header.GetHeader().c_str());
    if (!next) {
      return false;
    }
    curl_headers = next;
  }

  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, curl_headers);

  const bool is_https = absl::StartsWithIgnoreCase(url, "https://");
#ifdef CURLOPT_PROTOCOLS_STR
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, is_https ? "https" : "http,https");
  curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, is_https ? "https" : "http,https");
#else
  curl_easy_setopt(
      curl, CURLOPT_PROTOCOLS, is_https ? CURLPROTO_HTTPS : (CURLPROTO_HTTP | CURLPROTO_HTTPS));
  curl_easy_setopt(curl,
                   CURLOPT_REDIR_PROTOCOLS,
                   is_https ? CURLPROTO_HTTPS : (CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif

  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());

  WriteCallbackState write_state{&download->content, kMaxHttpDownloadBytes, false};
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteStringCallback);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &write_state);

  std::string new_etag;
  HeaderCallbackState header_state{&download->content, &new_etag};
  curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, HeaderCallback);
  curl_easy_setopt(curl, CURLOPT_HEADERDATA, &header_state);

  // Accept compressed encodings in the response, with strict size, redirect, and timeout caps.
  curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_MAXREDIRS, kHttpMaxRedirects);
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, kHttpConnectTimeoutSeconds);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, kHttpRequestTimeoutSeconds);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(
      curl, CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(kMaxHttpDownloadBytes));

  CURLcode res = curl_easy_perform(curl);

  long http_code = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

  if (write_state.limit_exceeded) {
    Logger::get()->warn(
        "Aborting download from {}: response size exceeded limit {}", url, kMaxHttpDownloadBytes);
    download->content.clear();
    return false;
  }

  if (res != CURLE_OK) {
    Logger::get()->warn(
        "Unable to download file url: {}, curl_error={}", url, curl_easy_strerror(res));
    download->content.clear();
    return false;
  }

  if (http_code == 304) {
    // File has not changed
    download->content.clear();
    download->content_unchanged = true;
    return true;
  }
  if (http_code != 200) {
    Logger::get()->warn("Unable to download file url: {}, http_code={}", url, http_code);
    download->content.clear();
    return false;
  }

  download->etag = new_etag;
  return true;
}

void GlobalInitializeHttp() {
  curl_global_init(CURL_GLOBAL_DEFAULT);
}

void GlobalCleanupHttp() {
  curl_global_cleanup();
}

}  // namespace aim
