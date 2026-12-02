#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

struct MIX_Audio;
struct MIX_Mixer;
struct MIX_Track;

namespace aim {

inline constexpr float kMaxSoundGain = 2.0f;
inline constexpr float kMinPitchModifier = 0.01f;
inline constexpr float kMaxPitchModifier = 100.0f;

float ClampAudioGain(float gain);
float ClampPitchModifier(float pitch_modifier);

struct PlaySoundOptions {
  std::optional<float> gain;
  std::optional<float> pitch_modifier;
};

class Sound {
 public:
  static std::unique_ptr<Sound> Load(MIX_Mixer* mixer, const std::filesystem::path& sound_path);
  ~Sound();

  void Play(PlaySoundOptions options = {});

  const std::vector<MIX_Track*>& tracks() const {
    return track_queue_;
  }

  Sound(const Sound&) = delete;
  Sound(Sound&&) = delete;
  Sound& operator=(const Sound&) = delete;
  Sound& operator=(Sound&&) = delete;

 private:
  Sound(MIX_Audio* audio, std::vector<MIX_Track*> track_queue);

  MIX_Audio* audio_;
  std::vector<MIX_Track*> track_queue_;
  int current_track_queue_index_ = 0;
};

}  // namespace aim
