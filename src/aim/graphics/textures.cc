#include "textures.h"

#include <bit>
#include <limits>

#include "aim/common/files.h"
#include "aim/common/log.h"
#include "aim/graphics/image.h"

namespace aim {

std::optional<Uint32> ComputeRgbaTextureByteSize(int width, int height) {
  if (width <= 0 || height <= 0) {
    return std::nullopt;
  }
  const uint64_t w = static_cast<uint64_t>(width);
  const uint64_t h = static_cast<uint64_t>(height);
  if (!IsValidImageDimensions(w, h)) {
    return std::nullopt;
  }
  const uint64_t bytes = w * h * 4ULL;
  if (bytes > std::numeric_limits<Uint32>::max()) {
    return std::nullopt;
  }
  return static_cast<Uint32>(bytes);
}

Texture::Texture(const std::filesystem::path& path, SDL_GPUDevice* device) : gpu_device_(device) {
  Image image(path);
  if (!image.is_loaded() || image.width() <= 0 || image.height() <= 0) {
    Logger::get()->error("Failed to load texture image: {}", path.string());
    return;
  }

  std::optional<Uint32> maybe_transfer_size =
      ComputeRgbaTextureByteSize(image.width(), image.height());
  if (!maybe_transfer_size) {
    Logger::get()->error("Texture image {} has unsupported dimensions: {}x{}",
                         path.string(),
                         image.width(),
                         image.height());
    return;
  }
  const Uint32 transfer_size = *maybe_transfer_size;

  SDL_Surface* image_surface = SDL_ConvertSurface(image.surface(), SDL_PIXELFORMAT_ABGR8888);
  if (image_surface == nullptr || image_surface->format != SDL_PIXELFORMAT_ABGR8888 ||
      image_surface->pixels == nullptr || image_surface->w != image.width() ||
      image_surface->h != image.height()) {
    SDL_DestroySurface(image_surface);
    return;
  }

  const size_t row_bytes = static_cast<size_t>(image.width()) * 4;
  if (image_surface->pitch < 0 || static_cast<size_t>(image_surface->pitch) < row_bytes) {
    Logger::get()->error("Invalid surface pitch {} for texture {}",
                         image_surface->pitch,
                         path.string());
    SDL_DestroySurface(image_surface);
    return;
  }

  SDL_GPUSamplerCreateInfo sampler_create_info{};
  sampler_create_info.min_filter = SDL_GPU_FILTER_LINEAR;
  sampler_create_info.mag_filter = SDL_GPU_FILTER_LINEAR;
  sampler_create_info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
  sampler_create_info.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
  sampler_create_info.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
  sampler_create_info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
  sampler_create_info.enable_anisotropy = true;
  sampler_create_info.max_anisotropy = 16;
  sampler_create_info.min_lod = 0;
  sampler_create_info.max_lod = 1000.0f;
  // sampler_create_info.mip_lod_bias = 0.1;

  sampler_ = SDL_CreateGPUSampler(device, &sampler_create_info);
  if (sampler_ == nullptr) {
    Logger::get()->error("Failed to create GPU sampler for {}: {}", path.string(), SDL_GetError());
    SDL_DestroySurface(image_surface);
    return;
  }

  SDL_GPUTextureCreateInfo create_info{};
  create_info.type = SDL_GPU_TEXTURETYPE_2D;
  create_info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
  create_info.width = image.width();
  create_info.height = image.height();
  create_info.layer_count_or_depth = 1;
  create_info.num_levels = GetMaxMipLevels(image.width(), image.height());
  create_info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
  texture_ = SDL_CreateGPUTexture(device, &create_info);
  if (texture_ == nullptr) {
    Logger::get()->error("Failed to create GPU texture for {}: {}", path.string(), SDL_GetError());
    SDL_DestroySurface(image_surface);
    return;
  }

  SDL_GPUTransferBufferCreateInfo transfer_create_info{};
  transfer_create_info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
  transfer_create_info.size = transfer_size;

  SDL_GPUTransferBuffer* transfer_buffer =
      SDL_CreateGPUTransferBuffer(device, &transfer_create_info);
  if (transfer_buffer == nullptr) {
    Logger::get()->error(
        "Failed to create GPU transfer buffer for {}: {}", path.string(), SDL_GetError());
    SDL_DestroySurface(image_surface);
    return;
  }

  Uint8* texture_transfer_ptr = (Uint8*)SDL_MapGPUTransferBuffer(device, transfer_buffer, true);
  if (texture_transfer_ptr == nullptr) {
    Logger::get()->error(
        "Failed to map GPU transfer buffer for {}: {}", path.string(), SDL_GetError());
    SDL_ReleaseGPUTransferBuffer(device, transfer_buffer);
    SDL_DestroySurface(image_surface);
    return;
  }
  if (static_cast<size_t>(image_surface->pitch) == row_bytes) {
    SDL_memcpy(texture_transfer_ptr, image_surface->pixels, transfer_size);
  } else {
    const Uint8* src_pixels = static_cast<const Uint8*>(image_surface->pixels);
    const size_t src_pitch = static_cast<size_t>(image_surface->pitch);
    for (int row = 0; row < image.height(); ++row) {
      SDL_memcpy(texture_transfer_ptr + static_cast<size_t>(row) * row_bytes,
                 src_pixels + static_cast<size_t>(row) * src_pitch,
                 row_bytes);
    }
  }
  SDL_UnmapGPUTransferBuffer(device, transfer_buffer);

  // Upload the transfer data to the GPU resources
  SDL_GPUCommandBuffer* upload_cmd_buffer = SDL_AcquireGPUCommandBuffer(device);
  if (upload_cmd_buffer == nullptr) {
    Logger::get()->error(
        "Failed to acquire GPU command buffer for {}: {}", path.string(), SDL_GetError());
    SDL_ReleaseGPUTransferBuffer(device, transfer_buffer);
    SDL_DestroySurface(image_surface);
    return;
  }

  SDL_GPUCopyPass* copy_pass = SDL_BeginGPUCopyPass(upload_cmd_buffer);
  SDL_GPUTextureTransferInfo texture_transfer_info{};
  texture_transfer_info.transfer_buffer = transfer_buffer;
  texture_transfer_info.offset = 0;

  SDL_GPUTextureRegion region{};
  region.texture = texture_;
  region.w = image.width();
  region.h = image.height();
  region.d = 1;
  SDL_UploadToGPUTexture(copy_pass, &texture_transfer_info, &region, true);

  SDL_EndGPUCopyPass(copy_pass);
  SDL_GenerateMipmapsForGPUTexture(upload_cmd_buffer, texture_);
  SDL_SubmitGPUCommandBuffer(upload_cmd_buffer);

  SDL_ReleaseGPUTransferBuffer(device, transfer_buffer);
  SDL_DestroySurface(image_surface);

  texture_sampler_binding_.texture = texture_;
  texture_sampler_binding_.sampler = sampler_;
  width_ = image.width();
  height_ = image.height();
  is_loaded_ = true;
}

Texture::~Texture() {
  if (texture_ != nullptr) {
    SDL_ReleaseGPUTexture(gpu_device_, texture_);
  }
  if (sampler_ != nullptr) {
    SDL_ReleaseGPUSampler(gpu_device_, sampler_);
  }
}

TextureManager::TextureManager(std::vector<std::filesystem::path> texture_folders,
                               SDL_GPUDevice* device)
    : texture_folders_(std::move(texture_folders)), gpu_device_(device) {}

Texture* TextureManager::GetTexture(const std::string& name) {
  auto it = texture_cache_.find(name);
  if (it != texture_cache_.end()) {
    return it->second.get();
  }

  if (!IsSafeFileName(name)) {
    Logger::get()->warn("Refusing to load texture with invalid filename \"{}\"", name);
    texture_cache_[name] = {};
    return nullptr;
  }

  // Need to load the texture
  for (auto& folder : texture_folders_) {
    auto path = ResolveFileUnderDirectory(folder, name);
    if (!path) {
      continue;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(*path, ec) || ec) {
      continue;
    }
    auto texture = std::make_unique<Texture>(*path, gpu_device_);
    if (texture->is_loaded()) {
      Texture* result = texture.get();
      texture_cache_[name] = std::move(texture);
      return result;
    }
  }
  // Cache empty pointer so we don't keep trying to read invalid textures.
  texture_cache_[name] = {};
  return nullptr;
}

int GetMaxMipLevels(int width, int height) {
  int max_dim = std::max(width, height);
  if (max_dim <= 0) return 0;

  // bit_width returns the number of bits needed to represent the value
  return std::bit_width(static_cast<unsigned int>(max_dim));
}

}  // namespace aim
