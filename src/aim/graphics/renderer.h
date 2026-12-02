#pragma once

#include <SDL3/SDL.h>

#include <filesystem>
#include <memory>
#include <vector>

#include "aim/common/times.h"
#include "aim/core/camera.h"
#include "aim/core/perf.h"
#include "aim/core/target.h"
#include "aim/proto/scenario.pb.h"
#include "aim/proto/settings.pb.h"
#include "aim/proto/theme.pb.h"

namespace aim {

struct RenderContext {
  RenderContext() {
    stopwatch = &default_stopwatch_;
    times = &default_times_;
  }
  RenderContext(const RenderContext&) = delete;
  RenderContext& operator=(const RenderContext&) = delete;

  ~RenderContext() {
    if (command_buffer != nullptr) {
      if (swapchain_texture != nullptr) {
        SDL_SubmitGPUCommandBuffer(command_buffer);
      } else {
        SDL_CancelGPUCommandBuffer(command_buffer);
      }
      command_buffer = nullptr;
      swapchain_texture = nullptr;
      swapchain_width = 0;
      swapchain_height = 0;
    }
  }

  SDL_GPUCommandBuffer* command_buffer = nullptr;
  SDL_GPUTexture* swapchain_texture = nullptr;
  Uint32 swapchain_width = 0;
  Uint32 swapchain_height = 0;
  SDL_GPURenderPass* render_pass = nullptr;
  const Stopwatch* stopwatch = nullptr;
  FrameTimes* times = nullptr;

 private:
  Stopwatch default_stopwatch_;
  FrameTimes default_times_;
};

class Renderer {
 public:
  Renderer() {}
  virtual ~Renderer() {}

  virtual void RenderImGui(std::optional<ImVec4> explicit_clear_color = {}) = 0;

  // Acquires a command buffer and swapchain texture into `ctx`.
  virtual bool AcquireSwapchain(RenderContext* ctx) = 0;

  virtual void RenderScenario(const glm::mat4& projection,
                              const Room& room,
                              ShotType::TypeCase shot_type,
                              const Theme& theme,
                              const HealthBarSettings& health_bar,
                              const std::vector<Target>& targets,
                              const LookAtInfo& look_at,
                              RenderContext* ctx = nullptr) = 0;

  virtual void Cleanup() = 0;
};

std::unique_ptr<Renderer> CreateRenderer(const std::vector<std::filesystem::path>& texture_dirs,
                                         const std::filesystem::path& shader_dir,
                                         ScreenInfo screen_info,
                                         SDL_GPUSampleCount msaa_sample_count,
                                         SDL_GPUDevice* device,
                                         SDL_Window* sdl_window);

}  // namespace aim
