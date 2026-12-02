#include "sound.h"

#include <cmath>
#include <string>

#include "SDL3_mixer/SDL_mixer.h"
#include "aim/common/collections.h"
#include "aim/common/files.h"
#include "glm/common.hpp"

namespace aim {
namespace {

constexpr const int kTrackQueueSize = 4;

}  // namespace

float ClampAudioGain(float gain) {
  if (!std::isfinite(gain)) {
    return 1.0f;
  }
  return glm::clamp<float>(gain, 0.0f, kMaxSoundGain);
}

float ClampPitchModifier(float pitch_modifier) {
  if (!std::isfinite(pitch_modifier)) {
    return 1.0f;
  }
  return glm::clamp<float>(pitch_modifier, kMinPitchModifier, kMaxPitchModifier);
}

std::unique_ptr<Sound> Sound::Load(MIX_Mixer* mixer, const std::filesystem::path& sound_path) {
  if (!PathExists(sound_path)) {
    return {};
  }
  MIX_Audio* audio = MIX_LoadAudio(mixer, sound_path.string().c_str(), true);
  if (audio == nullptr) {
    return {};
  }
  std::vector<MIX_Track*> track_queue;
  track_queue.reserve(kTrackQueueSize);
  auto cleanup = [&](MIX_Track* pending_track) {
    if (pending_track != nullptr) {
      MIX_DestroyTrack(pending_track);
    }
    for (MIX_Track* t : track_queue) {
      MIX_DestroyTrack(t);
    }
    MIX_DestroyAudio(audio);
  };
  for (int i = 0; i < kTrackQueueSize; ++i) {
    MIX_Track* track = MIX_CreateTrack(mixer);
    if (track == nullptr) {
      cleanup(nullptr);
      return {};
    }
    if (!MIX_SetTrackAudio(track, audio)) {
      cleanup(track);
      return {};
    }
    track_queue.push_back(track);
  }
  return std::unique_ptr<Sound>(new Sound(audio, std::move(track_queue)));
}

Sound::Sound(MIX_Audio* audio, std::vector<MIX_Track*> track_queue)
    : audio_(audio), track_queue_(std::move(track_queue)) {}

Sound::~Sound() {
  for (MIX_Track* track : track_queue_) {
    MIX_DestroyTrack(track);
  }
  MIX_DestroyAudio(audio_);
}

void Sound::Play(PlaySoundOptions options) {
  int i = current_track_queue_index_;
  if (!IsValidIndex(track_queue_, i)) {
    return;
  }
  current_track_queue_index_ = (current_track_queue_index_ + 1) % track_queue_.size();

  // Use a queue of tracks so that overlapping sounds don't cut each other off. This happens for the
  // hit sound being played in fast succession.
  MIX_Track* track = track_queue_[i];

  // Always set both gain and frequency ratio explicitly so pooled tracks never retain stale values
  // from prior plays.
  float gain = options.gain ? ClampAudioGain(*options.gain) : 1.0f;
  float pitch_modifier =
      options.pitch_modifier ? ClampPitchModifier(*options.pitch_modifier) : 1.0f;

  MIX_SetTrackGain(track, gain);
  MIX_SetTrackFrequencyRatio(track, pitch_modifier);
  MIX_PlayTrack(track, 0);
}

}  // namespace aim
