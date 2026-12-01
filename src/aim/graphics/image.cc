#include "image.h"

#include <array>
#include <fstream>
#include <vector>

#include "aim/common/log.h"
#include "wuffs_sdl_image.h"

namespace aim {
namespace {

constexpr std::array<uint8_t, 8> kPngSignature = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};

uint32_t ReadBigEndianU32(const uint8_t* ptr) {
  return (static_cast<uint32_t>(ptr[0]) << 24) | (static_cast<uint32_t>(ptr[1]) << 16) |
         (static_cast<uint32_t>(ptr[2]) << 8) | static_cast<uint32_t>(ptr[3]);
}

bool HasPngSignature(const std::vector<uint8_t>& buffer) {
  if (buffer.size() < kPngSignature.size()) {
    return false;
  }
  for (size_t i = 0; i < kPngSignature.size(); ++i) {
    if (buffer[i] != kPngSignature[i]) {
      return false;
    }
  }
  return true;
}

bool ValidatePngDimensionsBeforeDecode(const std::vector<uint8_t>& buffer,
                                       const std::filesystem::path& path) {
  if (!HasPngSignature(buffer)) {
    return true;
  }
  // PNG header layout: 8-byte signature + 4-byte length (13) + 4-byte "IHDR" + 4-byte width +
  // 4-byte height.
  if (buffer.size() < 24) {
    Logger::get()->warn("Truncated PNG header in image {}", path.string());
    return false;
  }
  uint32_t ihdr_len = ReadBigEndianU32(buffer.data() + 8);
  if (ihdr_len != 13 || buffer[12] != 'I' || buffer[13] != 'H' || buffer[14] != 'D' ||
      buffer[15] != 'R') {
    Logger::get()->warn("Invalid PNG IHDR chunk in image {}", path.string());
    return false;
  }
  uint32_t width = ReadBigEndianU32(buffer.data() + 16);
  uint32_t height = ReadBigEndianU32(buffer.data() + 20);
  if (!IsValidImageDimensions(width, height)) {
    Logger::get()->warn(
        "Refusing to decode image {} with invalid dimensions {}x{}", path.string(), width, height);
    return false;
  }
  return true;
}

}  // namespace

bool IsValidImageDimensions(uint64_t width, uint64_t height) {
  if (width == 0 || height == 0) {
    return false;
  }
  if (width > kMaxImageDimension || height > kMaxImageDimension) {
    return false;
  }
  return width <= kMaxImagePixelCount / height;
}

SDL_Surface* LoadImageSurface(const std::filesystem::path& path) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec) || ec) {
    Logger::get()->warn("Image file does not exist or is not a regular file: {}", path.string());
    return nullptr;
  }

  uintmax_t file_size = std::filesystem::file_size(path, ec);
  if (ec || file_size == 0 || file_size > kMaxImageFileSizeBytes) {
    Logger::get()->warn("Refusing to load image {} with invalid file size: {} bytes",
                        path.string(),
                        static_cast<uint64_t>(file_size));
    return nullptr;
  }

  std::ifstream file(path, std::ios::binary);
  if (!file) {
    Logger::get()->warn("Failed to open image file {}", path.string());
    return nullptr;
  }

  std::vector<uint8_t> buffer(static_cast<size_t>(file_size));
  file.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
  std::streamsize bytes_read = file.gcount();
  if (bytes_read <= 0 || (!file && !file.eof())) {
    Logger::get()->warn("Failed to read image file {}", path.string());
    return nullptr;
  }
  buffer.resize(static_cast<size_t>(bytes_read));

  // Guard against file growth between file_size() and read().
  if (file.peek() != std::ifstream::traits_type::eof()) {
    Logger::get()->warn("Image file {} grew while reading; refusing to decode", path.string());
    return nullptr;
  }

  if (!ValidatePngDimensionsBeforeDecode(buffer, path)) {
    return nullptr;
  }

  std::pair<SDL_Surface*, std::string> result = IMG_LoadWuffs_IO(buffer);
  SDL_Surface* surface = result.first;
  if (surface == nullptr) {
    Logger::get()->warn("Failed to load image {}, : {}", path.string(), result.second);
    return nullptr;
  }

  if (surface->w <= 0 || surface->h <= 0 ||
      !IsValidImageDimensions(static_cast<uint64_t>(surface->w),
                              static_cast<uint64_t>(surface->h))) {
    Logger::get()->warn("Decoded image {} has invalid dimensions {}x{}",
                        path.string(),
                        surface->w,
                        surface->h);
    SDL_DestroySurface(surface);
    return nullptr;
  }
  return surface;
}

Image::Image(const std::filesystem::path& path) {
  surface_ = LoadImageSurface(path);
  if (surface_ == nullptr) {
    Logger::get()->warn(
        "Failed to load image {}, IMG_GetError(): {}", path.string(), SDL_GetError());
    return;
  }
  width_ = surface_->w;
  height_ = surface_->h;
}

}  // namespace aim
