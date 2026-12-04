#include "application.h"

#include <filesystem>
#include <functional>
#include <memory>

#include "SDL3/SDL.h"  // IWYU pragma: keep
#include "SDL3/SDL_gpu.h"
#include "SDL3/SDL_video.h"
#include "SDL3_mixer/SDL_mixer.h"
#include "absl/cleanup/cleanup.h"
#include "absl/log/log_sink.h"
#include "absl/log/log_sink_registry.h"
#include "aim/common/backup.h"
#include "aim/common/files.h"
#include "aim/common/http.h"
#include "aim/common/log.h"
#include "aim/common/times.h"
#include "aim/core/bundle_manager.h"
#include "aim/core/bundle_pack_update_manager.h"
#include "aim/core/displays.h"
#include "aim/core/guide_manager.h"
#include "aim/core/history_manager.h"
#include "aim/core/labels_manager.h"
#include "aim/core/local_store.h"
#include "aim/core/msaa.h"
#include "aim/core/play_time_manager.h"
#include "aim/core/playlist_manager.h"
#include "aim/core/replay_manager.h"
#include "aim/core/scenario_manager.h"
#include "aim/core/settings_manager.h"
#include "aim/core/stats_manager.h"
#include "aim/core/version.h"
#include "aim/database/aim_db.h"
#include "aim/graphics/image.h"
#include "aim/graphics/renderer.h"
#include "aim/proto/settings.pb.h"
#include "glm/common.hpp"  // IWYU pragma: keep
#include "imgui.h"
#include "imgui/backends/imgui_impl_sdl3.h"
#include "imgui/backends/imgui_impl_sdlgpu3.h"
#include "implot.h"
#include "spdlog/sinks/rotating_file_sink.h"
#include "spdlog/spdlog.h"

namespace aim {
namespace {

void InitializeImGui(const std::string& imgui_ini_filename,
                     SDL_Window* sdl_window,
                     SDL_GPUDevice* gpu_device,
                     SDL_GPUSampleCount msaa_sample_count) {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImPlot::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  (void)io;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;  // Enable Keyboard Controls
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;   // Enable Gamepad Controls

  io.IniFilename = imgui_ini_filename.c_str();
  // io.IniFilename = nullptr;

  ImGuiStyle& style = ImGui::GetStyle();
  style.WindowRounding = 6;
  style.FrameRounding = 4;
  // style.Colors.

  // ImGui::StyleColorsDark();
  // SetupColorScheme();
  ImGui::StyleColorsClassic();
  style.Colors[ImGuiCol_WindowBg] = ImVec4(0.07f, 0.07f, 0.1f, 1.00f);
  style.Colors[ImGuiCol_PopupBg] = style.Colors[ImGuiCol_WindowBg];
  style.Colors[ImGuiCol_Tab] = ImVec4(0.2f, 0.2f, 0.3f, 1.00f);  // Dim inactive
  style.AntiAliasedLines = true;
  style.AntiAliasedFill = true;

  // Setup Platform/Renderer backends
  ImGui_ImplSDL3_InitForSDLGPU(sdl_window);
  ImGui_ImplSDLGPU3_InitInfo init_info = {};
  init_info.Device = gpu_device;
  init_info.ColorTargetFormat = SDL_GetGPUSwapchainTextureFormat(gpu_device, sdl_window);
  init_info.MSAASamples = msaa_sample_count;
  init_info.SwapchainComposition = SDL_GPU_SWAPCHAINCOMPOSITION_SDR;
  init_info.PresentMode = SDL_GPU_PRESENTMODE_VSYNC;
  ImGui_ImplSDLGPU3_Init(&init_info);
}

class AimAbslLogSink : public absl::LogSink {
 public:
  AimAbslLogSink(std::shared_ptr<spdlog::logger> logger) : logger_(std::move(logger)) {}
  void Send(const absl::LogEntry& entry) override;

 private:
  std::shared_ptr<spdlog::logger> logger_;
};

constexpr const int kMaxEventsToProcessPerFrame = 500;

const char* kImguiIniFile = "imgui.ini";

void CopyBundleFileIfNotExists(const char* file_name, FileSystem* fs) {
  auto src_dir = fs->GetBasePath("resources/bundles");
  auto dest_dir = fs->GetUserDataPath("bundles");
  if (src_dir.empty() || dest_dir.empty()) {
    return;
  }
  auto src = src_dir / file_name;
  auto dest = dest_dir / file_name;
  if (!PathExists(dest) && PathExists(src)) {
    std::error_code ec;
    std::filesystem::copy(src, dest, ec);
    if (ec) {
      Logger::get()->warn("Failed to copy {} to {}: {}", src.string(), dest.string(), ec.message());
    }
  }
}

void CopyInitialDirIfNotExists(const std::string& dir_name,
                               const std::string& dest_dir,
                               FileSystem* fs) {
  auto user_path = fs->GetUserDataPath(dest_dir);
  if (user_path.empty() || PathExists(user_path)) {
    return;
  }
  CreateDirectories(user_path);
  auto base_path = fs->GetBasePath("resources/" + dir_name);
  if (!base_path.empty() && PathExists(base_path)) {
    std::error_code ec;
    std::filesystem::copy(base_path, user_path, std::filesystem::copy_options::recursive, ec);
    if (ec) {
      Logger::get()->warn("Failed to copy initial directory {} to {}: {}",
                          base_path.string(),
                          user_path.string(),
                          ec.message());
    }
  }
}

std::optional<std::string> InitializeAimForgeFolder(FileSystem* fs) {
  auto resources_path = fs->GetUserDataPath("resources");
  if (!CreateDirectories(resources_path)) {
    return std::format("Unable to create folder \"{}\"", resources_path.string());
  }

  auto db_path = fs->GetUserDataPath("db");
  if (!CreateDirectories(db_path)) {
    return std::format("Unable to create folder \"{}\"", db_path.string());
  }

  auto db_backups_path = fs->GetUserDataPath("db/backups");
  if (!CreateDirectories(db_backups_path)) {
    return std::format("Unable to create folder \"{}\"", db_backups_path.string());
  }

  auto bundles_path = fs->GetUserDataPath("bundles");
  if (!CreateDirectories(bundles_path)) {
    return std::format("Unable to create folder \"{}\"", bundles_path.string());
  }

  // Copy Default.pack.bin to bundles folder if it does not exist.
  CopyBundleFileIfNotExists(kDefaultBundlePackFilename, fs);

  CopyInitialDirIfNotExists("themes", "resources/themes", fs);
  CopyInitialDirIfNotExists("textures", "resources/textures", fs);
  CopyInitialDirIfNotExists("sounds", "resources/sounds", fs);
  CopyInitialDirIfNotExists("crosshairs", "resources/crosshairs", fs);

  return {};
}

class ApplicationImpl : public Application {
 public:
  ApplicationImpl() {
    application_start_time_micros_ = GetNowEpochMicros();
    state_ = std::make_unique<ApplicationState>();
    file_system_ = std::make_unique<FileSystem>();

    CreateDirectories(file_system_->GetUserDataPath("db"));
    local_store_ = std::make_unique<LocalStore>(file_system_.get());

    scenario_manager_ = CreateScenarioManager();
    playlist_manager_ = CreatePlaylistManager();
    guide_manager_ = CreateGuideManager();
    settings_path_ = file_system_->GetUserDataPath("settings.json");

    {
      auto max_size = 1048576 * 2;
      auto max_files = 3;
      const std::string logger_name = "aim";
      logger_ = spdlog::get(logger_name);
      if (!logger_) {
        try {
          logger_ = spdlog::rotating_logger_mt(
              logger_name,
              file_system_->GetUserDataPath("logs/log_file.txt").string(),
              max_size,
              max_files);
          logger_->flush_on(spdlog::level::warn);
        } catch (const spdlog::spdlog_ex& ex) {
          logger_ = Logger::getInstance().logger();
          logger_->warn("Failed to initialize file logger: {}", ex.what());
        }
      }
      Logger::getInstance().SetLogger(logger_);

      absl_log_sink_ = std::make_unique<AimAbslLogSink>(logger_);
      absl::AddLogSink(absl_log_sink_.get());
    }
  }

  ~ApplicationImpl() override {
    // Clear anything holding onto screens before shutting down SDL.
    screen_stack_.clear();
    if (scenario_manager_) {
      // Ensure that the currently running scenario is cleared so the shared_ptr can be released.
      scenario_manager_->ClearCurrentScenario();
    }
    if (logo_texture_) {
      logo_texture_ = {};
    }

    if (logger_) {
      logger_->flush();
    }
    if (absl_log_sink_) {
      absl::RemoveLogSink(absl_log_sink_.get());
    }
    if (gpu_device_ != nullptr) {
      SDL_WaitForGPUIdle(gpu_device_);
    }

    auto implot_ctx = ImPlot::GetCurrentContext();
    if (implot_ctx != nullptr) {
      ImPlot::DestroyContext(implot_ctx);
    }
    if (imgui_initialized_) {
      ImGui_ImplSDLGPU3_Shutdown();
      ImGui_ImplSDL3_Shutdown();
      ImGui::DestroyContext();
    }

    if (gpu_device_ != nullptr) {
      if (crosshair_renderer_) {
        crosshair_renderer_ = {};
      }
      if (renderer_) {
        renderer_->Cleanup();
      }
      if (sdl_window_ != nullptr) {
        SDL_ReleaseWindowFromGPUDevice(gpu_device_, sdl_window_);
      }
      SDL_DestroyGPUDevice(gpu_device_);
    }
    if (sdl_window_ != nullptr) {
      SDL_DestroyWindow(sdl_window_);
    }
    if (icon_ != nullptr) {
      SDL_DestroySurface(icon_);
    }

    // Destroy background update tasks before HTTP and logger cleanup.
    bundle_pack_update_manager_.reset();

    // Destroy audio resources before shutting down SDL_mixer and SDL.
    sound_manager_.reset();
    if (sdl_mixer_ != nullptr) {
      MIX_DestroyMixer(sdl_mixer_);
      sdl_mixer_ = nullptr;
    }

    MIX_Quit();
    SDL_Quit();

    if (http_initialized_) {
      GlobalCleanupHttp();
    }

    Logger::getInstance().ResetToDefault();
    if (logger_) {
      logger_->flush();
    }
  }

  SDL_Window* sdl_window() override {
    return sdl_window_;
  }

  SDL_GPUDevice* gpu_device() override {
    return gpu_device_;
  }

  MsaaLevel GetCurrentMsaaLevel() override {
    return SampleCountToMsaaLevel(msaa_sample_count_);
  }

  bool HasInputFocus() override {
    return SDL_GetWindowFlags(sdl_window()) & SDL_WINDOW_INPUT_FOCUS;
  }

  ScreenInfo screen_info() override {
    return ScreenInfo(window_width_, window_height_);
  }

  Random& rand() override {
    return rand_;
  }

  SoundManager& sound_manager() override {
    return *sound_manager_.get();
  }

  StatsManager& stats_manager() override {
    return *stats_manager_;
  }

  PlayTimeManager& play_time_manager() override {
    return *play_time_manager_;
  }

  Renderer& renderer() override {
    return *renderer_.get();
  }

  FileSystem& file_system() override {
    return *file_system_.get();
  }

  FontManager& font_manager() override {
    return *font_manager_;
  }

  SettingsManager& settings_manager() override {
    return *settings_manager_;
  }

  ScenarioManager& scenario_manager() override {
    return *scenario_manager_;
  }

  PlaylistManager& playlist_manager() override {
    return *playlist_manager_;
  }

  GuideManager& guide_manager() override {
    return *guide_manager_;
  }

  BundleManager& bundle_manager() override {
    return *bundle_manager_;
  }

  BundlePackUpdateManager& bundle_pack_update_manager() override {
    return *bundle_pack_update_manager_;
  }

  HistoryManager& history_manager() override {
    return *history_manager_;
  }

  LabelsManager& labels_manager() override {
    return *labels_manager_;
  }

  LocalStore& local_store() override {
    return *local_store_;
  }

  CrosshairRenderer& crosshair_renderer() override {
    return *crosshair_renderer_;
  }

  ReplayManager& replay_manager() override {
    return *replay_manager_;
  }

  AimDb& db() override {
    return *db_;
  }

  spdlog::logger* logger() override {
    return logger_.get();
  }

  ApplicationState& state() override {
    return *state_.get();
  }

  Texture& logo_texture() override {
    return *logo_texture_;
  }

  bool is_audio_available() override {
    return sdl_mixer_ != nullptr;
  }

  float GetAppRunTimeSeconds() const override {
    i64 duration_micros = GetNowEpochMicros() - application_start_time_micros_;
    if (duration_micros > 0) {
      float duration_seconds = static_cast<float>(duration_micros) / 1000000.0f;
      return duration_seconds;
    }
    return 0.0f;
  }

  void EnableVsync() override {
    SDL_SetGPUSwapchainParameters(
        gpu_device_, sdl_window_, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_VSYNC);
  }

  void SetPresentMode(PresentMode present_mode) override {
    SDL_GPUPresentMode gpu_present_mode = SDL_GPU_PRESENTMODE_IMMEDIATE;
    switch (present_mode) {
      case PRESENT_MODE_IMMEDIATE:
        gpu_present_mode = SDL_GPU_PRESENTMODE_IMMEDIATE;
        break;
      case PRESENT_MODE_MAILBOX:
        gpu_present_mode = SDL_GPU_PRESENTMODE_MAILBOX;
        break;
      case PRESENT_MODE_VSYNC:
        gpu_present_mode = SDL_GPU_PRESENTMODE_VSYNC;
        break;
      default:
        break;
    }
    SDL_SetGPUSwapchainParameters(
        gpu_device_, sdl_window_, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, gpu_present_mode);
  }

  void RequestExit() override {
    should_exit_ = true;
  }

  void RequestRestart() override {
    should_restart_ = true;
  }

  // Returns whether the program should exit.
  bool RunMainLoop() override {
    std::vector<SDL_Event> events;
    events.resize(kMaxEventsToProcessPerFrame);

    while (true) {
      if (should_exit_) {
        return true;
      }
      if (should_restart_) {
        return false;
      }
      if (screen_stack_.size() == 0) {
        return true;
      }
      std::shared_ptr<Screen> current_screen = screen_stack_.back();
      for (size_t i = 0; i < screen_stack_.size() - 1; ++i) {
        screen_stack_[i]->EnsureDetached();
      }
      current_screen->EnsureAttached();
      current_screen->OnTickStart();

      if (current_screen->ShouldContinue()) {
        SDL_PumpEvents();
        // First see how many events are currently pending
        int current_event_count =
            SDL_PeepEvents(nullptr, 0, SDL_PEEKEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST);
        if (current_event_count > 0) {
          int max_to_read = std::min<int>(events.size(), current_event_count);
          int num_events = SDL_PeepEvents(
              events.data(), max_to_read, SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST);
          if (num_events > 0) {
            current_screen->OnEvents(std::span(events).subspan(0, num_events));
          }
        }
      }

      if (should_exit_) {
        return true;
      }

      if (current_screen->ShouldContinue()) {
        current_screen->OnTick();
      }

      current_screen->UpdateScreenStack();
    }

    return true;
  }

  std::shared_ptr<Screen> PopScreenInternal() override {
    if (screen_stack_.size() == 0) {
      return {};
    }
    std::shared_ptr<Screen> screen = screen_stack_.back();
    screen_stack_.pop_back();
    screen->EnsureDetached();
    return screen;
  }

  void PushScreenInternal(std::shared_ptr<Screen> screen) override {
    screen_stack_.push_back(std::move(screen));
  }

  std::shared_ptr<Screen> GetCurrentScreen() override {
    return screen_stack_.size() > 0 ? screen_stack_.back() : nullptr;
  }

  void ReturnToHomeScreen() override {
    GetCurrentScreen()->ReturnHome();
  }

  void PushNextScreen(std::shared_ptr<Screen> next_screen) override {
    GetCurrentScreen()->PushNextScreen(std::move(next_screen));
  }

  void PopCurrentScreen() override {
    GetCurrentScreen()->PopSelf();
  }

  int GetScreenStackSize() const override {
    return screen_stack_.size();
  }

  bool BeginFullscreenWindow(const std::string& id) override {
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2((float)window_width_, (float)window_height_));
    return ImGui::Begin(id.c_str(),
                        nullptr,
                        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                            ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoResize |
                            ImGuiWindowFlags_NoScrollbar);
    // ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);
  }

  std::optional<std::string> InitializeWindow(const Stopwatch& stopwatch) {
    auto& trace = state_->initialization_times.window_trace;

    state_->initialization_times.window.start = stopwatch.GetElapsedMicros();
    auto init_done_cleanup = absl::MakeCleanup(
        [&]() { state_->initialization_times.window.end = stopwatch.GetElapsedMicros(); });

    state_->initialization_times.sdl.start = stopwatch.GetElapsedMicros();

    trace.Add("SDL_Init");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
      return std::format("SDL initialization failed: {}", SDL_GetError());
    }

    state_->initialization_times.audio.start = stopwatch.GetElapsedMicros();
    trace.Add("MIX_Init");
    if (!MIX_Init()) {
      return std::format("SDL audio initialization failed: {}", SDL_GetError());
    }

    trace.Add("MIX_CreateMixerDevice");
    sdl_mixer_ = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);

    state_->initialization_times.audio.end = stopwatch.GetElapsedMicros();

    std::optional<Settings> settings_from_file;
    if (!ReadSettingsFile(settings_path_, &settings_from_file)) {
      return std::format("Settings file is invalid: {}", settings_path_.string());
    }

    {
      auto display = SelectDisplay(settings_from_file);
      if (!display) {
        return "Unable to find display";
      }
      display_ = *display;

      SDL_Rect bounds{};
      if (!SDL_GetDisplayBounds(display_.display_id, &bounds)) {
        return std::format("Failed to get display bounds: {}", SDL_GetError());
      }

      SDL_PropertiesID props = SDL_CreateProperties();
      if (props == 0) {
        return std::format("Failed to create window properties: {}", SDL_GetError());
      }
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, bounds.x);
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, bounds.y);
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, 0);
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, 0);
      SDL_WindowFlags window_flags =
          (SDL_WindowFlags)(SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, window_flags);

      sdl_window_ = SDL_CreateWindowWithProperties(props);
      SDL_DestroyProperties(props);
      if (sdl_window_ == nullptr) {
        return std::format("Failed to create window: {}", SDL_GetError());
      }
    }

    trace.Add("SDL_CreateGPUDevice");
    // SDL_SetHint(SDL_HINT_GPU_DRIVER, "vulkan");
    bool prefer_vulkan = true;
    if (prefer_vulkan) {
      gpu_device_ = SDL_CreateGPUDevice(
          SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL,
          kIsDebugBuild,
          "vulkan");
    }
    if (gpu_device_ == nullptr) {
      // Fallback to search for any renderer
      gpu_device_ = SDL_CreateGPUDevice(
          SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL,
          kIsDebugBuild,
          nullptr);
    }
    if (gpu_device_ == nullptr) {
      return std::format("Failed to create GPU device: {}", SDL_GetError());
    }

    trace.Add("SDL_ClaimWindowForGPUDevice");
    if (!SDL_ClaimWindowForGPUDevice(gpu_device_, sdl_window_)) {
      return std::format("Failed to claim window for GPU device: {}", SDL_GetError());
    }
    EnableVsync();

    trace.Add("SDL_GetWindowSize");

    bool use_usable_bounds = false;
#if __APPLE__
    // The laptop notch messes things up. Need a more reliable way to get this screen size.
    use_usable_bounds = true;
#endif

    if (use_usable_bounds) {
      SDL_Rect safe_area{};
      if (!SDL_GetDisplayUsableBounds(display_.display_id, &safe_area)) {
        return std::format("Failed to get display usable bounds: {}", SDL_GetError());
      }
      window_width_ = safe_area.w;
      window_height_ = safe_area.h;
    } else {
      if (!SDL_GetWindowSize(sdl_window_, &window_width_, &window_height_)) {
        return std::format("Failed to get window size  : {}", SDL_GetError());
      }
    }

    state_->initialization_times.sdl.end = stopwatch.GetElapsedMicros();

    bool set_icon = true;
#ifdef _WIN32
    set_icon = false;
#endif
    if (set_icon) {
      trace.Add("SetIcon");
      auto logo_path = file_system_->GetBasePath("resources/images/logo.png");
      icon_ = LoadImageSurface(logo_path.string().c_str());
      if (icon_ != nullptr) {
        SDL_SetWindowIcon(sdl_window_, icon_);
      } else {
        logger_->warn(
            "Could not load icon at {}. SDL_Error: {}", logo_path.string(), SDL_GetError());
      }
    }

    auto msaa_level = MsaaLevel::MSAA_LEVEL_UNKNOWN;
    if (settings_from_file) {
      msaa_level = settings_from_file->msaa_level();
    }
    msaa_sample_count_ = GetMsaaSampleCount(sdl_window_, gpu_device_, msaa_level);

    imgui_ini_filename_ = file_system_->GetUserDataPath(kImguiIniFile).string();
    InitializeImGui(imgui_ini_filename_, sdl_window_, gpu_device_, msaa_sample_count_);
    imgui_initialized_ = true;

    trace.Add("InitDone");
    return {};
  }

  // Initialization that should not fail unless the application can not realistically function.
  // Should be fast and able to use UiScreen after this is called.
  std::optional<std::string> InitializeCritical(const Stopwatch& stopwatch) {
    GlobalInitializeHttp();
    http_initialized_ = true;

    bool is_new_user = !PathExists(file_system_->GetUserDataPath());

    auto maybe_error = InitializeAimForgeFolder(file_system_.get());
    if (maybe_error) {
      logger_->warn("Failed to initialize aim forge folder. {}", *maybe_error);
      return maybe_error;
    }
    db_ = CreateAimDb(file_system_->GetUserDataPath("db/aim.db"));
    maybe_error = db_->GetInitializationError();
    if (maybe_error) {
      return maybe_error;
    }
    replay_manager_ = CreateReplayManager();

    play_time_manager_ = std::make_unique<PlayTimeManager>(db_.get());
    bundle_manager_ = CreateBundleManager(
        file_system_.get(), playlist_manager_.get(), scenario_manager_.get(), guide_manager_.get());
    stats_manager_ = CreateStatsManager(db_.get());
    history_manager_ = CreateHistoryManager(db_.get());
    labels_manager_ = CreateLabelsManager(db_.get());
    settings_manager_ = CreateSettingsManager(settings_path_,
                                              file_system_->GetUserDataPath("resources/themes"),
                                              file_system_->GetUserDataPath("resources/textures"),
                                              file_system_->GetUserDataPath("resources/crosshairs"),
                                              db_.get(),
                                              history_manager_.get());
    std::vector<std::filesystem::path> sound_dirs = {
        file_system_->GetUserDataPath("resources/sounds"),
        file_system_->GetBasePath("resources/sounds"),
    };
    sound_manager_ = std::make_unique<SoundManager>(sdl_mixer_, sound_dirs);
    bundle_pack_update_manager_ = CreateBundlePackUpdateManager(
        file_system_.get(), bundle_manager_.get(), local_store_.get());

    auto settings_status = settings_manager_->Initialize();
    if (!settings_status.ok()) {
      return "Unable to load settings.json";
    }

    std::vector<std::filesystem::path> texture_dirs = {
        file_system_->GetUserDataPath("resources/textures"),
        file_system_->GetBasePath("resources/textures"),
    };
    std::filesystem::path shader_dir = file_system_->GetBasePath("shaders/compiled");
    if (shader_dir.empty() || !PathExists(shader_dir)) {
      return std::format("Compiled shader folder missing at \"{}\".", shader_dir.string());
    }
    renderer_ = CreateRenderer(
        texture_dirs, shader_dir, screen_info(), msaa_sample_count_, gpu_device_, sdl_window_);
    if (!renderer_) {
      return "Failed to initialize renderer.";
    }

    crosshair_renderer_ = std::make_unique<CrosshairRenderer>(
        file_system_->GetUserDataPath("resources/crosshairs"), gpu_device_);

    logo_texture_ = std::make_unique<Texture>(
        file_system_->GetBasePath("resources/images/logo.png"), gpu_device_);

    auto fonts_path = file_system_->GetBasePath("resources/fonts");
    font_manager_ = std::make_unique<FontManager>(fonts_path);
    if (!font_manager_->LoadFonts()) {
      return std::format("Unable to load fonts from \"{}\"", fonts_path.string());
    }

    MaybeBackupAimDb(settings_manager_->GetCurrentSettings().db_backups());

    return {};
  }

  void MaybeBackupAimDb(const BackupSettings& settings) {
    if (settings.disable_backups()) {
      return;
    }

    auto backup_dir = file_system_->GetUserDataPath("db/backups");
    if (backup_dir.empty()) {
      return;
    }
    std::string now_date = GetNowBackupDate();

    BackupOptions options;
    options.backup_every_n_days = 1;
    options.max_backups = 12;
    if (settings.has_max_backups_to_keep()) {
      options.max_backups = settings.max_backups_to_keep();
    }
    if (settings.has_backup_every_n_days()) {
      options.backup_every_n_days = settings.backup_every_n_days();
    }

    BackupActions actions = GetBackupActions(backup_dir, "aim_", options, now_date);
    if (actions.make_new_backup) {
      if (!db_) {
        return;
      }
      auto backup_path =
          file_system_->GetUserDataPath(std::format("db/backups/aim_{}.db", now_date));
      if (backup_path.empty() || !db_->BackupTo(backup_path)) {
        Logger::get()->warn("Failed to create aim.db backup: {}", backup_path.string());
        return;
      }
    }
    for (const std::filesystem::path& delete_backup : actions.delete_backups) {
      if (!RemoveFile(delete_backup)) {
        Logger::get()->warn("Failed to delete aim.db backup: {}", delete_backup.string());
      }
    }
  }

  void Initialize() {
    Stopwatch stopwatch;
    stopwatch.Start();

    auto settings = settings_manager_->GetCurrentSettings();
    if (settings.max_render_fps() <= 0) {
      auto updater = settings_manager_->CreateUpdater();
      float fps = std::round(display_.refresh_rate * 2);
      updater.settings.set_max_render_fps(fps);
      if (fps < 230) {
        updater.settings.set_present_mode(PresentMode::PRESENT_MODE_MAILBOX);
      }
      updater.SaveIfChangesMade("");
    }

    sound_manager_->LoadSounds(settings_manager_->GetCurrentSettings());

    state_->initialization_times.load_bundles.start = stopwatch.GetElapsedMicros();
    // TODO: Show error messages in dialog.
    bundle_manager_->LoadBundlesFromDisk();
    state_->initialization_times.load_bundles.end = stopwatch.GetElapsedMicros();

    playlist_manager_->RegisterDependencies(settings_manager_.get(), scenario_manager_.get());
    guide_manager_->RegisterSetttingManager(settings_manager_.get());

    scenario_manager_->RegisterRenameListener(
        std::bind_front(&PlaylistManager::RenameScenarioInAllPlaylists, playlist_manager_.get()));
    scenario_manager_->RegisterRenameListener(
        std::bind_front(&GuideManager::RenameScenarioInAllGuides, guide_manager_.get()));
    scenario_manager_->RegisterRenameListener(
        std::bind_front(&SettingsManager::RenameScenario, settings_manager_.get()));
    playlist_manager_->RegisterRenameListener(
        std::bind_front(&GuideManager::RenamePlaylistInAllGuides, guide_manager_.get()));

    scenario_manager_->RegisterRenameListener(std::bind_front(&AimDb::RenameScenario, db_.get()));
    playlist_manager_->RegisterRenameListener(std::bind_front(&AimDb::RenamePlaylist, db_.get()));
    guide_manager_->RegisterRenameListener(std::bind_front(&AimDb::RenameGuide, db_.get()));

    auto clear_caches_on_rename = [this](const std::string& old_name, const std::string& new_name) {
      history_manager_->ClearCache();
      labels_manager_->ClearCache();
    };
    scenario_manager_->RegisterRenameListener(clear_caches_on_rename);
    playlist_manager_->RegisterRenameListener(clear_caches_on_rename);
    guide_manager_->RegisterRenameListener(clear_caches_on_rename);

    bool no_recent_playlist = history_manager_->GetCachedRecentNames(ObjectType::PLAYLIST)->empty();
    if (no_recent_playlist) {
      // Initialize first startup to have a playlist selected and in recents.
      history_manager_->UpdateRecentView(ObjectType::PLAYLIST, "VDIM Intermediate S5 - Clicking I");
      history_manager_->UpdateRecentView(ObjectType::PLAYLIST, "AF Static Speed Ladder Levels");
      history_manager_->UpdateRecentView(ObjectType::PLAYLIST, "AF Clicking");
      history_manager_->UpdateRecentView(ObjectType::SCENARIO, "AF Static3");
    }
  }

  std::string GetDebugInfoString() override {
    std::string result;

    auto add = [&](const std::string& line) { result += (line + "\n"); };

    add(std::format("Version: {}", kAimForgeVersion));
    add("");

    {
      add(std::format("Display info ({})", display_.name));

      add(std::format("Refresh rate: {}", display_.refresh_rate));
      add(std::format("Display size: w={}, h={}", display_.width, display_.height));

      SDL_Rect safe_area{};
      if (SDL_GetDisplayUsableBounds(display_.display_id, &safe_area)) {
        add(std::format("Display usable bounds: w={}, h={}, x={}, y={}",
                        safe_area.w,
                        safe_area.h,
                        safe_area.x,
                        safe_area.y));
      } else {
        add(std::format("Display usable bounds: unavailable ({})", SDL_GetError()));
      }
    }

    add("");

    {
      int width = 0;
      int height = 0;
      if (SDL_GetWindowSize(sdl_window_, &width, &height)) {
        add(std::format("Window size: w={}, h={}", width, height));
      } else {
        add(std::format("Window size: unavailable ({})", SDL_GetError()));
      }

      width = 0;
      height = 0;
      if (SDL_GetWindowSizeInPixels(sdl_window_, &width, &height)) {
        add(std::format("Window size in pixels: w={}, h={}", width, height));
      } else {
        add(std::format("Window size in pixels: unavailable ({})", SDL_GetError()));
      }

      add(std::format("Pixel density: {}", SDL_GetWindowPixelDensity(sdl_window_)));

      SDL_Rect safe_area{};
      if (SDL_GetWindowSafeArea(sdl_window_, &safe_area)) {
        add(std::format("Window safe area: w={}, h={}, x={}, y={}",
                        safe_area.w,
                        safe_area.h,
                        safe_area.x,
                        safe_area.y));
      } else {
        add(std::format("Window safe area: unavailable ({})", SDL_GetError()));
      }
    }

    add("");

    add(std::format("MSAA sample count: {}", SampleCountToInt(msaa_sample_count_)));
    const char* driver_name_ptr = SDL_GetGPUDeviceDriver(gpu_device_);
    std::string driver_name = driver_name_ptr != nullptr ? driver_name_ptr : "invalid";
    add(std::format("GPU device driver: {}", driver_name));

    add("");
    add("Settings");
    add(MessageToJson(settings_manager_->GetCurrentSettings()));

    return result;
  }

 private:
  SDL_Window* sdl_window_ = nullptr;
  SDL_Surface* icon_ = nullptr;
  SDL_GPUDevice* gpu_device_ = nullptr;
  MIX_Mixer* sdl_mixer_ = nullptr;
  SDL_GPUSampleCount msaa_sample_count_ = SDL_GPU_SAMPLECOUNT_1;
  DisplayInfo display_{};

  int window_width_ = -1;
  int window_height_ = -1;

  Random rand_;

  // Core infrastructure & storage (declared first so they are destroyed last).
  std::shared_ptr<spdlog::logger> logger_;
  std::unique_ptr<AimAbslLogSink> absl_log_sink_;
  std::unique_ptr<FileSystem> file_system_;
  std::unique_ptr<AimDb> db_;
  std::unique_ptr<LocalStore> local_store_;
  std::unique_ptr<HistoryManager> history_manager_;
  std::unique_ptr<SettingsManager> settings_manager_;

  // Domain managers (depend on core storage/settings declared above).
  std::unique_ptr<PlayTimeManager> play_time_manager_;
  std::unique_ptr<StatsManager> stats_manager_;
  std::unique_ptr<LabelsManager> labels_manager_;
  std::unique_ptr<ScenarioManager> scenario_manager_;
  std::unique_ptr<PlaylistManager> playlist_manager_;
  std::unique_ptr<GuideManager> guide_manager_;
  std::unique_ptr<BundleManager> bundle_manager_;
  std::unique_ptr<BundlePackUpdateManager> bundle_pack_update_manager_;
  std::unique_ptr<ReplayManager> replay_manager_;

  // Media, rendering, and UI resources (destroyed first).
  std::unique_ptr<SoundManager> sound_manager_;
  std::unique_ptr<FontManager> font_manager_;
  std::unique_ptr<Renderer> renderer_;
  std::unique_ptr<CrosshairRenderer> crosshair_renderer_;
  std::unique_ptr<Texture> logo_texture_;
  std::string imgui_ini_filename_;

  std::vector<std::shared_ptr<Screen>> screen_stack_;
  std::unique_ptr<ApplicationState> state_;

  bool should_exit_ = false;
  bool should_restart_ = false;
  i64 application_start_time_micros_ = 0;
  bool imgui_initialized_ = false;
  bool http_initialized_ = false;
  std::filesystem::path settings_path_;
};

}  // namespace

void AimAbslLogSink::Send(const absl::LogEntry& entry) {
  auto message = entry.text_message();
  absl::LogSeverity severity = entry.log_severity();
  if (severity > absl::LogSeverity::kWarning) {
    logger_->error(message);
  } else if (severity == absl::LogSeverity::kWarning) {
    logger_->warn(message);
  } else {
    logger_->info(message);
  }
}

std::unique_ptr<Application> CreateNewApplication() {
  Stopwatch stopwatch;
  stopwatch.Start();
  auto application = std::unique_ptr<ApplicationImpl>(new ApplicationImpl());
  application->state().initialization_times.total.start = stopwatch.GetElapsedMicros();

  auto maybe_error = application->InitializeWindow(stopwatch);
  if (maybe_error) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,
                             "FpsAimForge Window Initialization Error",
                             maybe_error->c_str(),
                             nullptr);
    return {};
  }

  maybe_error = application->InitializeCritical(stopwatch);
  if (maybe_error) {
    SDL_ShowSimpleMessageBox(
        SDL_MESSAGEBOX_ERROR, "FpsAimForge Initialization Error", maybe_error->c_str(), nullptr);
    return {};
  }

  application->Initialize();
  application->logger()->flush();
  application->state().initialization_times.total.end = stopwatch.GetElapsedMicros();

  return application;
}

}  // namespace aim
