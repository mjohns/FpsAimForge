#include "system.h"

#include <cctype>

#include "absl/strings/match.h"
#include "aim/common/log.h"

#ifdef _WIN32
// #include <Windows.h>
// #include <shellapi.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace aim {
namespace {

#ifdef _WIN32
std::wstring Utf8ToWString(const std::string& str) {
  if (str.empty()) return std::wstring();
  int size_needed = MultiByteToWideChar(
      CP_UTF8, MB_ERR_INVALID_CHARS, str.c_str(), static_cast<int>(str.length()), NULL, 0);
  if (size_needed <= 0) {
    return std::wstring();
  }

  std::wstring wstrTo(size_needed, 0);
  int written = MultiByteToWideChar(CP_UTF8,
                                    MB_ERR_INVALID_CHARS,
                                    str.c_str(),
                                    static_cast<int>(str.length()),
                                    &wstrTo[0],
                                    size_needed);
  if (written <= 0) {
    return std::wstring();
  }
  return wstrTo;
}
#endif

}  // namespace

bool IsValidBrowserUrl(std::string_view url) {
  std::string_view rest;
  if (absl::StartsWithIgnoreCase(url, "https://")) {
    rest = url.substr(8);
  } else if (absl::StartsWithIgnoreCase(url, "http://")) {
    rest = url.substr(7);
  } else {
    return false;
  }

  if (rest.empty()) {
    return false;
  }

  // Reject control characters (including NUL, CR, LF), whitespace, quotes, and backslashes.
  for (unsigned char c : url) {
    if (c <= 0x20 || c == 0x7f || c == '"' || c == '\\') {
      return false;
    }
  }

  // Extract authority (everything before '/', '?', or '#').
  size_t authority_end = rest.find_first_of("/?#");
  std::string_view authority =
      (authority_end == std::string_view::npos) ? rest : rest.substr(0, authority_end);
  if (authority.empty()) {
    return false;
  }

  // Reject userinfo ('@') in authority to prevent host-confusion tricks.
  if (authority.find('@') != std::string_view::npos) {
    return false;
  }

  std::string_view host;
  std::string_view port;
  bool has_port = false;
  if (authority.front() == '[') {
    // Bracketed IPv6 literal, e.g. [::1] or [::1]:8080
    size_t close_bracket = authority.find(']');
    if (close_bracket == std::string_view::npos || close_bracket <= 1) {
      return false;
    }
    host = authority.substr(1, close_bracket - 1);
    for (char c : host) {
      bool ok = std::isxdigit(static_cast<unsigned char>(c)) || c == ':' || c == '.';
      if (!ok) {
        return false;
      }
    }
    if (close_bracket + 1 < authority.size()) {
      if (authority[close_bracket + 1] != ':') {
        return false;
      }
      has_port = true;
      port = authority.substr(close_bracket + 2);
    }
  } else {
    size_t colon = authority.find(':');
    if (colon != std::string_view::npos) {
      host = authority.substr(0, colon);
      has_port = true;
      port = authority.substr(colon + 1);
    } else {
      host = authority;
    }

    if (host.empty() || host.front() == '.' || host.back() == '.' || host.front() == '-') {
      return false;
    }
    bool prev_dot = false;
    for (char c : host) {
      unsigned char uc = static_cast<unsigned char>(c);
      if (c == '.') {
        if (prev_dot) {
          return false;
        }
        prev_dot = true;
      } else if (std::isalnum(uc) || c == '-') {
        prev_dot = false;
      } else {
        return false;
      }
    }
  }

  if (has_port) {
    if (port.empty() || port.size() > 5) {
      return false;
    }
    int port_num = 0;
    for (char c : port) {
      if (!std::isdigit(static_cast<unsigned char>(c))) {
        return false;
      }
      port_num = port_num * 10 + (c - '0');
    }
    if (port_num < 1 || port_num > 65535) {
      return false;
    }
  }

  return true;
}

bool RunPosixSystemCommand(const std::string& command, const std::vector<std::string>& args) {
#ifndef _WIN32

  pid_t pid;

  std::vector<char*> c_args;
  c_args.reserve(args.size() + 2);
  c_args.push_back(const_cast<char*>(command.c_str()));

  // Add the rest of the arguments
  for (const auto& arg : args) {
    c_args.push_back(const_cast<char*>(arg.c_str()));
  }
  // Must be null-terminated
  c_args.push_back(nullptr);

  int status = posix_spawnp(&pid, command.c_str(), nullptr, nullptr, c_args.data(), environ);
  if (status != 0) {
    return false;
  }

  int exit_status;
  if (waitpid(pid, &exit_status, 0) == -1) {
    return false;
  }

  // WIFEXITED checks if the process terminated normally (e.g., wasn't killed by a signal)
  // WEXITSTATUS extracts the actual exit code (0 usually indicates success)
  return WIFEXITED(exit_status) && (WEXITSTATUS(exit_status) == 0);
#else
  return false;
#endif
}

bool OpenUrlInBrowser(const std::string& url) {
  if (!IsValidBrowserUrl(url)) {
    Logger::get()->warn("Refusing to open invalid URL in browser");
    return false;
  }
#ifdef _WIN32
  std::wstring wUrl = Utf8ToWString(url);
  if (wUrl.empty()) {
    return false;
  }
  HINSTANCE result = ShellExecuteW(NULL, L"open", wUrl.c_str(), NULL, NULL, SW_SHOWNORMAL);

  // ShellExecute returns a value greater than 32 if it succeeds
  return reinterpret_cast<INT_PTR>(result) > 32;
#elif __APPLE__
  return RunPosixSystemCommand("open", {url});
#else
  return RunPosixSystemCommand("xdg-open", {url});
#endif
}

}  // namespace aim
