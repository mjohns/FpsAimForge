#include "aim/graphics/textures.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <vector>

#include "aim/graphics/image.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

using namespace aim;

using ::testing::Eq;
using ::testing::Optional;

namespace {

std::filesystem::path MakeTempImagePath(const std::string& filename) {
  auto dir = std::filesystem::temp_directory_path() / "fpsaimforge_textures_test";
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  return dir / filename;
}

void WriteBytes(const std::filesystem::path& path, const std::vector<uint8_t>& bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  ASSERT_TRUE(out.is_open());
  out.write(reinterpret_cast<const char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));
  ASSERT_TRUE(out.good());
}

// Builds a PNG signature + IHDR chunk header with the specified dimensions.
std::vector<uint8_t> MakePngHeaderWithDimensions(uint32_t width, uint32_t height) {
  std::vector<uint8_t> data = {
      0x89,
      'P',
      'N',
      'G',
      '\r',
      '\n',
      0x1A,
      '\n',  // PNG signature
      0x00,
      0x00,
      0x00,
      0x0D,  // IHDR length = 13
      'I',
      'H',
      'D',
      'R',  // chunk type
      static_cast<uint8_t>((width >> 24) & 0xFF),
      static_cast<uint8_t>((width >> 16) & 0xFF),
      static_cast<uint8_t>((width >> 8) & 0xFF),
      static_cast<uint8_t>(width & 0xFF),
      static_cast<uint8_t>((height >> 24) & 0xFF),
      static_cast<uint8_t>((height >> 16) & 0xFF),
      static_cast<uint8_t>((height >> 8) & 0xFF),
      static_cast<uint8_t>(height & 0xFF),
      8,
      6,
      0,
      0,
      0,  // 8-bit RGBA
      0,
      0,
      0,
      0,  // dummy CRC
  };
  return data;
}

}  // namespace

uint32_t GetVulkanCalculatedMipLevel(uint32_t height, uint32_t width) {
  return static_cast<uint32_t>(std::floor(std::log2(std::max(width, height)))) + 1;
}

TEST(TexturesTest, GetMaxMipLevels) {
  EXPECT_THAT(GetMaxMipLevels(96, 86), Eq(7));
  EXPECT_THAT(GetVulkanCalculatedMipLevel(96, 86), Eq(7));

  EXPECT_THAT(GetMaxMipLevels(1024, 1024), Eq(11));
  EXPECT_THAT(GetVulkanCalculatedMipLevel(1024, 1024), Eq(11));
  EXPECT_THAT(GetMaxMipLevels(1026, 1024), Eq(11));
  EXPECT_THAT(GetVulkanCalculatedMipLevel(1026, 1024), Eq(11));
}

TEST(TexturesTest, IsValidImageDimensions) {
  EXPECT_TRUE(IsValidImageDimensions(1, 1));
  EXPECT_TRUE(IsValidImageDimensions(1024, 1024));
  EXPECT_TRUE(IsValidImageDimensions(8192, 8192));
  EXPECT_TRUE(IsValidImageDimensions(16384, 4096));

  EXPECT_FALSE(IsValidImageDimensions(0, 10));
  EXPECT_FALSE(IsValidImageDimensions(10, 0));
  EXPECT_FALSE(IsValidImageDimensions(kMaxImageDimension + 1, 1));
  EXPECT_FALSE(IsValidImageDimensions(1, kMaxImageDimension + 1));
  // Exceeds pixel budget even though each side <= kMaxImageDimension.
  EXPECT_FALSE(IsValidImageDimensions(16384, 16384));
  // Would overflow 32-bit byte size (65536 * 16385 * 4 > UINT32_MAX).
  EXPECT_FALSE(IsValidImageDimensions(65536, 16385));
}

TEST(TexturesTest, ComputeRgbaTextureByteSize) {
  EXPECT_THAT(ComputeRgbaTextureByteSize(1, 1), Optional(Eq(4u)));
  EXPECT_THAT(ComputeRgbaTextureByteSize(1024, 512), Optional(Eq(1024u * 512u * 4u)));
  EXPECT_THAT(ComputeRgbaTextureByteSize(8192, 8192), Optional(Eq(8192u * 8192u * 4u)));

  EXPECT_THAT(ComputeRgbaTextureByteSize(0, 10), Eq(std::nullopt));
  EXPECT_THAT(ComputeRgbaTextureByteSize(-1, 10), Eq(std::nullopt));
  EXPECT_THAT(ComputeRgbaTextureByteSize(16384, 16384), Eq(std::nullopt));
  EXPECT_THAT(ComputeRgbaTextureByteSize(65536, 16385), Eq(std::nullopt));
  EXPECT_THAT(ComputeRgbaTextureByteSize(std::numeric_limits<int>::max(), 2), Eq(std::nullopt));
}

TEST(TexturesTest, LoadImageSurfaceRejectsOversizedPngHeaders) {
  auto overflow_path = MakeTempImagePath("overflow_ihdr.png");
  WriteBytes(overflow_path, MakePngHeaderWithDimensions(65536, 16385));
  EXPECT_EQ(LoadImageSurface(overflow_path), nullptr);

  auto pixel_budget_path = MakeTempImagePath("pixel_budget_ihdr.png");
  WriteBytes(pixel_budget_path, MakePngHeaderWithDimensions(16384, 16384));
  EXPECT_EQ(LoadImageSurface(pixel_budget_path), nullptr);

  auto empty_path = MakeTempImagePath("empty.png");
  WriteBytes(empty_path, {});
  EXPECT_EQ(LoadImageSurface(empty_path), nullptr);

  // Directory path should be rejected cleanly.
  EXPECT_EQ(LoadImageSurface(overflow_path.parent_path()), nullptr);

  std::error_code ec;
  std::filesystem::remove(overflow_path, ec);
  std::filesystem::remove(pixel_budget_path, ec);
  std::filesystem::remove(empty_path, ec);
}

TEST(TexturesTest, LoadImageSurfaceLoadsValidPng) {
  // Minimal valid 1x1 RGBA PNG.
  const std::vector<uint8_t> kValid1x1Png = {
      0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48,
      0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00,
      0x00, 0x1F, 0x15, 0xC4, 0x89, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x44, 0x41, 0x54, 0x78,
      0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0xF0, 0x1F, 0x00, 0x05, 0x00, 0x01, 0xFF, 0x89, 0x99,
      0x3D, 0x1D, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
  };
  auto valid_path = MakeTempImagePath("valid_1x1.png");
  WriteBytes(valid_path, kValid1x1Png);

  SDL_Surface* surface = LoadImageSurface(valid_path);
  ASSERT_NE(surface, nullptr);
  EXPECT_EQ(surface->w, 1);
  EXPECT_EQ(surface->h, 1);
  SDL_DestroySurface(surface);

  std::error_code ec;
  std::filesystem::remove(valid_path, ec);
}

TEST(TexturesTest, TextureManagerRejectsPathTraversalAndInvalidNames) {
  auto root = std::filesystem::temp_directory_path() / "fpsaimforge_texture_mgr_test";
  auto tex_dir = root / "textures";
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(tex_dir, ec);

  // Put a valid PNG outside tex_dir.
  const std::vector<uint8_t> kValid1x1Png = {
      0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48,
      0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00,
      0x00, 0x1F, 0x15, 0xC4, 0x89, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x44, 0x41, 0x54, 0x78,
      0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0xF0, 0x1F, 0x00, 0x05, 0x00, 0x01, 0xFF, 0x89, 0x99,
      0x3D, 0x1D, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
  };
  WriteBytes(root / "outside.png", kValid1x1Png);

  // Passing nullptr GPU device is safe here because invalid names are rejected before Texture
  // construction.
  TextureManager mgr({tex_dir}, nullptr);
  EXPECT_EQ(mgr.GetTexture(""), nullptr);
  EXPECT_EQ(mgr.GetTexture("."), nullptr);
  EXPECT_EQ(mgr.GetTexture(".."), nullptr);
  EXPECT_EQ(mgr.GetTexture("../outside.png"), nullptr);
  EXPECT_EQ(mgr.GetTexture("..\\outside.png"), nullptr);
  EXPECT_EQ(mgr.GetTexture((root / "outside.png").string()), nullptr);
  EXPECT_EQ(mgr.GetTexture("\\\\attacker\\share\\evil.png"), nullptr);
  EXPECT_EQ(mgr.GetTexture("bad*char?.png"), nullptr);

  std::filesystem::remove_all(root, ec);
}
