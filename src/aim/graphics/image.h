#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>

#include "SDL3/SDL.h"  // IWYU pragma: keep

namespace aim {

inline constexpr size_t kMaxImageFileSizeBytes = 32ULL * 1024ULL * 1024ULL;
inline constexpr uint32_t kMaxImageDimension = 16384;
inline constexpr uint64_t kMaxImagePixelCount = 8192ULL * 8192ULL;

bool IsValidImageDimensions(uint64_t width, uint64_t height);

SDL_Surface* LoadImageSurface(const std::filesystem::path& path);

class Image {
 public:
  explicit Image(const std::filesystem::path& path);

  ~Image() {
    if (surface_ != nullptr) {
      SDL_DestroySurface(surface_);
    }
  }

  bool is_loaded() {
    return surface_ != nullptr;
  }

  int width() {
    return width_;
  }

  int height() {
    return height_;
  }

  SDL_Surface* surface() {
    return surface_;
  }

  Image(const Image&) = delete;
  Image(Image&&) = delete;
  Image& operator=(const Image&) = delete;
  Image& operator=(Image&&) = delete;

 private:
  SDL_Surface* surface_ = nullptr;
  int width_ = 0;
  int height_ = 0;
};

}  // namespace aim
