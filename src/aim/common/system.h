#pragma once

#ifdef _WIN32
#include <Windows.h>
#include <shellapi.h>
#endif

#include <string>
#include <string_view>
#include <vector>

namespace aim {

bool RunPosixSystemCommand(const std::string& command, const std::vector<std::string>& args);

bool IsValidBrowserUrl(std::string_view url);

bool OpenUrlInBrowser(const std::string& url);

}  // namespace aim
