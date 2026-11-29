#pragma once

#include <optional>
#include <string>
#include <vector>

#include "SDL3/SDL_error.h"
#include "SDL3/SDL_video.h"
#include "absl/cleanup/cleanup.h"
#include "aim/common/log.h"
#include "aim/proto/settings.pb.h"

namespace aim {

struct DisplayInfo {
  std::string name;
  SDL_DisplayID display_id = 0;
  float refresh_rate = 0.0f;
  int width = 0;
  int height = 0;
  bool is_primary = false;
};

static std::optional<DisplayInfo> GetDisplayInfo(SDL_DisplayID display_id) {
  const SDL_DisplayMode* display_mode = SDL_GetCurrentDisplayMode(display_id);
  if (display_mode == nullptr) {
    Logger::get()->warn("Unable to read display information {}: {}", display_id, SDL_GetError());
    return {};
  }
  SDL_DisplayID primary_display_id = SDL_GetPrimaryDisplay();
  DisplayInfo display;
  display.display_id = display_id;
  display.refresh_rate = display_mode->refresh_rate;
  display.width = display_mode->w;
  display.height = display_mode->h;
  display.is_primary = primary_display_id == display_id;

  const char* name = SDL_GetDisplayName(display_id);
  if (name != nullptr) {
    display.name = name;
  }
  return display;
}

static std::vector<DisplayInfo> ListDisplays() {
  std::vector<DisplayInfo> result;

  int num_displays = 0;
  SDL_DisplayID* displays = SDL_GetDisplays(&num_displays);
  auto display_cleanup = absl::MakeCleanup([=] {
    if (displays != nullptr) {
      SDL_free(displays);
    }
  });

  for (int i = 0; i < num_displays; ++i) {
    SDL_DisplayID display_id = displays[i];
    auto display = GetDisplayInfo(display_id);
    if (display) {
      result.push_back(*display);
    }
  }

  return result;
}

static std::optional<DisplayInfo> SelectDisplay(const std::optional<Settings>& settings) {
  std::string explicit_display_name;
  if (settings) {
    explicit_display_name = settings->explicit_display_name();
  }

  auto displays = ListDisplays();
  if (displays.empty()) {
    return {};
  }

  if (!explicit_display_name.empty()) {
    // Try to find a a display with matching name.
    for (const DisplayInfo& display : displays) {
      if (display.name == explicit_display_name) {
        return display;
      }
    }
  }

  // Select the monitor with the highest refresh rate.
  DisplayInfo result = displays[0];
  float highest_refresh_rate = -1.0f;
  for (const DisplayInfo& display : displays) {
    if (display.refresh_rate < highest_refresh_rate) {
      continue;
    }
    if (display.refresh_rate == highest_refresh_rate && !display.is_primary) {
      continue;
    }
    result = display;
    highest_refresh_rate = display.refresh_rate;
  }

  return result;
}

}  // namespace aim
