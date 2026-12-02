#include "aim/audio/sound.h"

#include <cmath>
#include <filesystem>
#include <limits>
#include <vector>

#include "SDL3/SDL_audio.h"
#include "SDL3_mixer/SDL_mixer.h"
#include "aim/audio/sound_manager.h"
#include "gtest/gtest.h"

namespace aim {
namespace {

std::filesystem::path GetSoundsDir() {
  return std::filesystem::path(TEST_DATA_DIR).parent_path().parent_path() / "resources" / "sounds";
}

class SoundAudioTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(MIX_Init());
    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_F32;
    spec.channels = 2;
    spec.freq = 48000;
    mixer_ = MIX_CreateMixer(&spec);
    ASSERT_NE(mixer_, nullptr);
  }

  void TearDown() override {
    if (mixer_ != nullptr) {
      MIX_DestroyMixer(mixer_);
      mixer_ = nullptr;
    }
    MIX_Quit();
  }

  MIX_Mixer* mixer_ = nullptr;
};

TEST(SoundClampTest, ClampAudioGainHandlesBoundsAndNonFinite) {
  EXPECT_FLOAT_EQ(ClampAudioGain(0.0f), 0.0f);
  EXPECT_FLOAT_EQ(ClampAudioGain(0.75f), 0.75f);
  EXPECT_FLOAT_EQ(ClampAudioGain(1.0f), 1.0f);
  EXPECT_FLOAT_EQ(ClampAudioGain(2.0f), 2.0f);
  EXPECT_FLOAT_EQ(ClampAudioGain(-1.5f), 0.0f);
  EXPECT_FLOAT_EQ(ClampAudioGain(10.0f), kMaxSoundGain);
  EXPECT_FLOAT_EQ(ClampAudioGain(std::numeric_limits<float>::quiet_NaN()), 1.0f);
  EXPECT_FLOAT_EQ(ClampAudioGain(std::numeric_limits<float>::infinity()), 1.0f);
  EXPECT_FLOAT_EQ(ClampAudioGain(-std::numeric_limits<float>::infinity()), 1.0f);
}

TEST(SoundClampTest, ClampPitchModifierHandlesBoundsAndNonFinite) {
  EXPECT_FLOAT_EQ(ClampPitchModifier(0.01f), 0.01f);
  EXPECT_FLOAT_EQ(ClampPitchModifier(1.0f), 1.0f);
  EXPECT_FLOAT_EQ(ClampPitchModifier(2.5f), 2.5f);
  EXPECT_FLOAT_EQ(ClampPitchModifier(100.0f), 100.0f);
  EXPECT_FLOAT_EQ(ClampPitchModifier(0.0f), kMinPitchModifier);
  EXPECT_FLOAT_EQ(ClampPitchModifier(-5.0f), kMinPitchModifier);
  EXPECT_FLOAT_EQ(ClampPitchModifier(500.0f), kMaxPitchModifier);
  EXPECT_FLOAT_EQ(ClampPitchModifier(std::numeric_limits<float>::quiet_NaN()), 1.0f);
  EXPECT_FLOAT_EQ(ClampPitchModifier(std::numeric_limits<float>::infinity()), 1.0f);
  EXPECT_FLOAT_EQ(ClampPitchModifier(-std::numeric_limits<float>::infinity()), 1.0f);
}

TEST_F(SoundAudioTest, PlayResetsPooledTrackGainAndPitchWhenOmitted) {
  std::filesystem::path sound_path = GetSoundsDir() / "hit.ogg";
  ASSERT_TRUE(std::filesystem::exists(sound_path));

  auto sound = Sound::Load(mixer_, sound_path);
  ASSERT_NE(sound, nullptr);
  ASSERT_FALSE(sound->tracks().empty());

  const size_t track_count = sound->tracks().size();

  // Play with custom gain and pitch modifier across every pooled track.
  PlaySoundOptions custom;
  custom.gain = 0.25f;
  custom.pitch_modifier = 2.5f;
  for (size_t i = 0; i < track_count; ++i) {
    sound->Play(custom);
  }
  for (MIX_Track* track : sound->tracks()) {
    EXPECT_FLOAT_EQ(MIX_GetTrackGain(track), 0.25f);
    EXPECT_FLOAT_EQ(MIX_GetTrackFrequencyRatio(track), 2.5f);
  }

  // Subsequent plays omitting gain/pitch must explicitly reset every pooled track back to 1.0f.
  for (size_t i = 0; i < track_count; ++i) {
    sound->Play(PlaySoundOptions{});
  }
  for (MIX_Track* track : sound->tracks()) {
    EXPECT_FLOAT_EQ(MIX_GetTrackGain(track), 1.0f);
    EXPECT_FLOAT_EQ(MIX_GetTrackFrequencyRatio(track), 1.0f);
  }

  // Out-of-range and non-finite options must be clamped/sanitized cleanly.
  PlaySoundOptions invalid_low;
  invalid_low.gain = -3.0f;
  invalid_low.pitch_modifier = -2.0f;
  sound->Play(invalid_low);
  EXPECT_FLOAT_EQ(MIX_GetTrackGain(sound->tracks()[0]), 0.0f);
  EXPECT_FLOAT_EQ(MIX_GetTrackFrequencyRatio(sound->tracks()[0]), kMinPitchModifier);

  PlaySoundOptions invalid_high;
  invalid_high.gain = 50.0f;
  invalid_high.pitch_modifier = 500.0f;
  sound->Play(invalid_high);
  EXPECT_FLOAT_EQ(MIX_GetTrackGain(sound->tracks()[1 % track_count]), kMaxSoundGain);
  EXPECT_FLOAT_EQ(MIX_GetTrackFrequencyRatio(sound->tracks()[1 % track_count]), kMaxPitchModifier);

  PlaySoundOptions invalid_nan;
  invalid_nan.gain = std::numeric_limits<float>::quiet_NaN();
  invalid_nan.pitch_modifier = std::numeric_limits<float>::infinity();
  sound->Play(invalid_nan);
  EXPECT_FLOAT_EQ(MIX_GetTrackGain(sound->tracks()[2 % track_count]), 1.0f);
  EXPECT_FLOAT_EQ(MIX_GetTrackFrequencyRatio(sound->tracks()[2 % track_count]), 1.0f);
}

TEST_F(SoundAudioTest, LoadSoundsResetsMasterGainWhenClearedAndClampsInvalid) {
  SoundManager manager(mixer_, {GetSoundsDir()});

  Settings settings;
  settings.mutable_sounds()->set_master_volume_level(0.4f);
  manager.LoadSounds(settings);
  EXPECT_FLOAT_EQ(MIX_GetMixerGain(mixer_), 0.4f);

  // Clearing master_volume_level must reset mixer gain to 1.0f.
  settings.mutable_sounds()->clear_master_volume_level();
  manager.LoadSounds(settings);
  EXPECT_FLOAT_EQ(MIX_GetMixerGain(mixer_), 1.0f);

  // Out-of-range and NaN values must clamp/default cleanly.
  settings.mutable_sounds()->set_master_volume_level(9.0f);
  manager.LoadSounds(settings);
  EXPECT_FLOAT_EQ(MIX_GetMixerGain(mixer_), kMaxSoundGain);

  settings.mutable_sounds()->set_master_volume_level(-2.0f);
  manager.LoadSounds(settings);
  EXPECT_FLOAT_EQ(MIX_GetMixerGain(mixer_), 0.0f);

  settings.mutable_sounds()->set_master_volume_level(std::numeric_limits<float>::quiet_NaN());
  manager.LoadSounds(settings);
  EXPECT_FLOAT_EQ(MIX_GetMixerGain(mixer_), 1.0f);
}

TEST_F(SoundAudioTest, InvalidSoundPathsDoNotThrow) {
  EXPECT_NO_THROW({
    EXPECT_EQ(Sound::Load(mixer_, "nonexistent*sound?<>|.ogg"), nullptr);
  });

  SoundManager manager(mixer_, {"nonexistent*dir?<>|", GetSoundsDir() / "hit.ogg"});
  EXPECT_NO_THROW({
    EXPECT_TRUE(manager.ListSounds().empty());
  });
}

}  // namespace
}  // namespace aim
