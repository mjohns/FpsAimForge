#include "aim/core/guide_manager.h"

#include <filesystem>
#include <optional>
#include <utility>
#include <vector>

#include "aim/common/files.h"
#include "aim/common/times.h"
#include "aim/core/settings_manager.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

using namespace aim;

using ::protobuf_matchers::EqualsProto;
using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::Pair;
using ::testing::UnorderedElementsAre;

TEST(GuideManagerTest, RenamePlaylistInAllGuides) {
  auto mgr = CreateGuideManager();

  GuideDef original_guide;
  auto* section = original_guide.add_sections();
  section->add_playlists("B P1");
  section->add_playlists("B P1 15cm");
  section->add_playlists("B P2 15cm");
  section->add_playlists("B P2");

  mgr->UpdateGuide("B Guide", original_guide);

  mgr->RenamePlaylistInAllGuides("B P1", "B P1 New");

  auto guide = mgr->GetGuide("B Guide");

  GuideDef expected_updated_guide;
  section = expected_updated_guide.add_sections();
  section->add_playlists("B P1 New");
  section->add_playlists("B P1 New 15cm");
  section->add_playlists("B P2 15cm");
  section->add_playlists("B P2");

  ASSERT_TRUE(guide.has_value());
  EXPECT_THAT(guide->def, EqualsProto(expected_updated_guide));
}

TEST(GuideManagerTest, RenameGuide) {
  auto mgr = CreateGuideManager();

  GuideDef original_guide;
  auto* section = original_guide.add_sections();
  section->add_playlists("B P1");
  section->add_guides("B Guide");
  section->add_guides("B G2");
  section->add_guides("B Guide Other");

  mgr->UpdateGuide("B Guide", original_guide);

  mgr->RenameGuide("B Guide", "B Guide Updated");

  auto guide = mgr->GetGuide("B Guide Updated");

  GuideDef expected_updated_guide;
  section = expected_updated_guide.add_sections();
  section->add_playlists("B P1");
  section->add_guides("B Guide Updated");
  section->add_guides("B G2");
  section->add_guides("B Guide Other");

  ASSERT_TRUE(guide.has_value());
  EXPECT_THAT(guide->def, EqualsProto(expected_updated_guide));
}

TEST(GuideManagerTest, RenameGuide_MissingOldNameReturnsFalseAndDoesNotNotifyListeners) {
  auto mgr = CreateGuideManager();
  int listener_calls = 0;
  mgr->RegisterRenameListener([&](const std::string&, const std::string&) { ++listener_calls; });
  mgr->ClearDirtyBundles();

  EXPECT_FALSE(mgr->RenameGuide("B Missing", "B New"));
  EXPECT_EQ(listener_calls, 0);
  EXPECT_THAT(mgr->GetDirtyBundles(), ::testing::IsEmpty());
}

TEST(GuideManagerTest, UpdateGetNormalizeAndBundleExport) {
  auto mgr = CreateGuideManager();

  EXPECT_FALSE(mgr->GetGuide("B Missing").has_value());

  GuideDef raw_def;
  auto* sec = raw_def.add_sections();
  sec->set_text("Section 1");
  sec->add_playlists("B P1 25cm L2");
  sec->add_guides("B Sub 30cm");

  mgr->UpdateGuide("B Main", raw_def);
  mgr->UpdateGuide("B2 Other", GuideDef{});

  EXPECT_THAT(*mgr->guide_names(), ElementsAre("B Main", "B2 Other"));
  EXPECT_THAT(mgr->GetAllRelativeNamesInBundle("B"), ElementsAre("Main"));
  EXPECT_THAT(mgr->GetDirtyBundles(), UnorderedElementsAre("B", "B2"));

  // Stored playlists and guides should have normalized dynamic suffixes.
  auto guide = mgr->GetGuide("B Main");
  ASSERT_TRUE(guide.has_value());
  ASSERT_EQ(guide->def.sections_size(), 1);
  EXPECT_THAT(guide->def.sections(0).playlists(), ElementsAre("B P1 L2 25cm"));
  EXPECT_THAT(guide->def.sections(0).guides(), ElementsAre("B Sub 30cm"));

  // Looking up with a dynamic suffix resolves the base guide and keeps the requested name.
  auto dynamic_guide = mgr->GetGuide("B Main 25cm");
  ASSERT_TRUE(dynamic_guide.has_value());
  EXPECT_EQ(dynamic_guide->name, "B Main 25cm");
  EXPECT_THAT(dynamic_guide->def, EqualsProto(guide->def));

  // AddGuidesForBundle exports only guides belonging to the requested bundle.
  BundleFile bundle_file;
  mgr->AddGuidesForBundle("B", &bundle_file);
  ASSERT_EQ(bundle_file.guides_size(), 1);
  EXPECT_EQ(bundle_file.guides(0).name(), "Main");
  EXPECT_THAT(bundle_file.guides(0).def(), EqualsProto(guide->def));
}

TEST(GuideManagerTest, AutoCm360AndLevelsCm360GuidesWithAndWithoutSettings) {
  auto mgr = CreateGuideManager();

  // Default cm360 values when no SettingsManager is registered.
  auto cm_guide = mgr->GetGuide("B P1 cm360");
  ASSERT_TRUE(cm_guide.has_value());
  EXPECT_EQ(cm_guide->name, "B P1 cm360");
  ASSERT_EQ(cm_guide->def.sections_size(), 1);
  const auto& playlists = cm_guide->def.sections(0).playlists();
  ASSERT_EQ(playlists.size(), static_cast<int>(kDefaultCm360s.size()) + 1);
  EXPECT_EQ(playlists[0], "B P1");
  EXPECT_EQ(playlists[1], "B P1 10cm");
  EXPECT_EQ(playlists[playlists.size() - 1], "B P1 90cm");

  // Levels cm360 variation preserves "Levels" in generated playlist names.
  auto levels_cm_guide = mgr->GetGuide("B S1 Levels cm360");
  ASSERT_TRUE(levels_cm_guide.has_value());
  ASSERT_EQ(levels_cm_guide->def.sections_size(), 1);
  EXPECT_EQ(levels_cm_guide->def.sections(0).playlists(0), "B S1 Levels");
  EXPECT_EQ(levels_cm_guide->def.sections(0).playlists(1), "B S1 Levels 10cm");

  // Custom default_cm_per_360s from SettingsManager overrides defaults.
  auto temp_dir = std::filesystem::temp_directory_path() /
                  ("gtest_guide_mgr_" + std::to_string(GetNowEpochMicros()));
  ASSERT_TRUE(CreateDirectories(temp_dir));
  {
    auto settings_mgr = CreateSettingsManager(temp_dir / "settings.json",
                                              temp_dir / "themes",
                                              temp_dir / "textures",
                                              temp_dir / "crosshairs",
                                              nullptr,
                                              nullptr);
    ASSERT_TRUE(settings_mgr->Initialize().ok());
    settings_mgr->GetMutableCurrentSettings()->add_default_cm_per_360s(20);
    settings_mgr->GetMutableCurrentSettings()->add_default_cm_per_360s(40);
    mgr->RegisterSetttingManager(settings_mgr.get());

    auto custom_guide = mgr->GetGuide("B P1 cm360");
    ASSERT_TRUE(custom_guide.has_value());
    ASSERT_EQ(custom_guide->def.sections_size(), 1);
    EXPECT_THAT(custom_guide->def.sections(0).playlists(),
                ElementsAre("B P1", "B P1 20cm", "B P1 40cm"));
    mgr->RegisterSetttingManager(nullptr);
  }
  std::error_code ec;
  std::filesystem::remove_all(temp_dir, ec);
}

TEST(GuideManagerTest, QuickCopyDeleteCurrentAndReload) {
  auto mgr = CreateGuideManager();

  // Copying a missing guide returns empty string.
  EXPECT_EQ(mgr->QuickCopyGuide("B Missing", "USER"), "");

  GuideDef def;
  def.add_sections()->add_playlists("B P1");
  mgr->UpdateGuide("B Guide", def);
  mgr->ClearDirtyBundles();

  EXPECT_EQ(mgr->QuickCopyGuide("B Guide", "USER"), "USER Guide Copy");
  EXPECT_EQ(mgr->QuickCopyGuide("B Guide", "USER"), "USER Guide Copy (1)");
  EXPECT_THAT(mgr->GetDirtyBundles(), ElementsAre("USER"));

  auto copy = mgr->GetGuide("USER Guide Copy");
  ASSERT_TRUE(copy.has_value());
  EXPECT_THAT(copy->def, EqualsProto(def));

  mgr->SetCurrentGuide("USER Guide Copy");
  EXPECT_EQ(mgr->current_guide_name(), "USER Guide Copy");
  ASSERT_TRUE(mgr->GetCurrentGuide().has_value());
  EXPECT_EQ(mgr->GetCurrentGuide()->name, "USER Guide Copy");

  mgr->ClearDirtyBundles();
  EXPECT_TRUE(mgr->DeleteGuide("USER Guide Copy"));
  EXPECT_FALSE(mgr->GetGuide("USER Guide Copy").has_value());
  EXPECT_THAT(mgr->GetDirtyBundles(), ElementsAre("USER"));

  // Reload lifecycle replaces guides.
  BundleFile bundle;
  auto* g = bundle.add_guides();
  g->set_name("Reloaded");
  *g->mutable_def() = def;

  mgr->StartReload();
  mgr->LoadGuidesFromBundle("B3", bundle);
  mgr->FinishReload();
  EXPECT_THAT(*mgr->guide_names(), ElementsAre("B3 Reloaded"));
}

TEST(GuideManagerTest, RenameGuideCollisionCurrentGuideCrossBundleAndListeners) {
  auto mgr = CreateGuideManager();

  GuideDef g1_def;
  g1_def.add_sections()->add_playlists("B1 P1");
  mgr->UpdateGuide("B1 G1", g1_def);
  mgr->UpdateGuide("B1 Existing", GuideDef{});

  GuideDef ref_def;
  auto* sec = ref_def.add_sections();
  sec->add_guides("B1 G1");
  sec->add_guides("B1 G1 cm360");
  mgr->UpdateGuide("B2 Referrer", ref_def);

  mgr->SetCurrentGuide("B1 G1");
  mgr->ClearDirtyBundles();

  std::vector<std::pair<std::string, std::string>> listener_events;
  mgr->RegisterRenameListener([&](const std::string& old_name, const std::string& new_name) {
    listener_events.emplace_back(old_name, new_name);
  });

  EXPECT_FALSE(mgr->RenameGuide("B1 G1", "B1 G1"));
  EXPECT_FALSE(mgr->RenameGuide("B1 G1", "B1 Existing"));
  EXPECT_THAT(listener_events, IsEmpty());
  EXPECT_THAT(mgr->GetDirtyBundles(), IsEmpty());

  ASSERT_TRUE(mgr->RenameGuide("B1 G1", "B3 G1New"));
  EXPECT_EQ(mgr->current_guide_name(), "B3 G1New");
  EXPECT_THAT(listener_events, ElementsAre(Pair("B1 G1", "B3 G1New")));
  EXPECT_THAT(mgr->GetDirtyBundles(), UnorderedElementsAre("B1", "B2", "B3"));

  auto updated_referrer = mgr->GetGuide("B2 Referrer");
  ASSERT_TRUE(updated_referrer.has_value());
  EXPECT_THAT(updated_referrer->def.sections(0).guides(),
              ElementsAre("B3 G1New", "B3 G1New cm360"));
}

TEST(GuideManagerTest, RenamePlaylistInAllGuidesOnlyDirtiesModifiedBundles) {
  auto mgr = CreateGuideManager();

  GuideDef affected;
  affected.add_sections()->add_playlists("B1 P1 25cm");
  mgr->UpdateGuide("B1 Affected", affected);

  GuideDef untouched;
  untouched.add_sections()->add_playlists("B2 Other");
  mgr->UpdateGuide("B2 Untouched", untouched);

  mgr->ClearDirtyBundles();
  mgr->RenamePlaylistInAllGuides("B1 P1 15cm", "B3 P1Renamed 30cm");

  EXPECT_THAT(mgr->GetDirtyBundles(), ElementsAre("B1"));
  auto updated = mgr->GetGuide("B1 Affected");
  ASSERT_TRUE(updated.has_value());
  EXPECT_THAT(updated->def.sections(0).playlists(), ElementsAre("B3 P1Renamed 25cm"));
}

TEST(GuideManagerTest, RenameScenarioInAllGuidesUpdatesDynamicPlaylistsGuidesAndCurrentGuide) {
  auto mgr = CreateGuideManager();

  GuideDef affected;
  auto* sec = affected.add_sections();
  sec->add_playlists("B1 S1 Levels");
  sec->add_playlists("B1 S1 Levels 25cm");
  sec->add_playlists("B1 S1 Poke Levels");
  sec->add_playlists("B1 S1 cm360");
  sec->add_playlists("B1 S1 Poke cm360");
  // Regular playlist with the same base name must not be touched by a scenario rename.
  sec->add_playlists("B1 S1");
  sec->add_playlists("B1 S1 25cm");
  sec->add_guides("B1 S1 Levels cm360");
  sec->add_guides("B1 S1 Poke Levels cm360");
  // Regular guide and playlist cm360 guide with same base name must not be touched.
  sec->add_guides("B1 S1");
  sec->add_guides("B1 S1 cm360");
  mgr->UpdateGuide("B1 Affected", affected);

  GuideDef untouched;
  untouched.add_sections()->add_playlists("B2 Other Levels");
  mgr->UpdateGuide("B2 Untouched", untouched);

  mgr->SetCurrentGuide("B1 S1 Levels cm360");
  mgr->ClearDirtyBundles();

  mgr->RenameScenarioInAllGuides("B1 S1", "B3 S1Renamed");

  EXPECT_EQ(mgr->current_guide_name(), "B3 S1Renamed Levels cm360");
  EXPECT_THAT(mgr->GetDirtyBundles(), ElementsAre("B1"));

  auto updated = mgr->GetGuide("B1 Affected");
  ASSERT_TRUE(updated.has_value());
  EXPECT_THAT(updated->def.sections(0).playlists(),
              ElementsAre("B3 S1Renamed Levels",
                          "B3 S1Renamed Levels 25cm",
                          "B3 S1Renamed Poke Levels",
                          "B3 S1Renamed cm360",
                          "B3 S1Renamed Poke cm360",
                          "B1 S1",
                          "B1 S1 25cm"));
  EXPECT_THAT(updated->def.sections(0).guides(),
              ElementsAre("B3 S1Renamed Levels cm360",
                          "B3 S1Renamed Poke Levels cm360",
                          "B1 S1",
                          "B1 S1 cm360"));

  // Renaming a regular playlist with the same base name must not touch dynamic scenario playlists.
  mgr->ClearDirtyBundles();
  mgr->RenamePlaylistInAllGuides("B3 S1Renamed", "B3 P1Renamed");
  EXPECT_THAT(mgr->GetDirtyBundles(), IsEmpty());
  updated = mgr->GetGuide("B1 Affected");
  ASSERT_TRUE(updated.has_value());
  EXPECT_EQ(updated->def.sections(0).playlists(0), "B3 S1Renamed Levels");
  EXPECT_EQ(updated->def.sections(0).playlists(3), "B3 S1Renamed cm360");
}
