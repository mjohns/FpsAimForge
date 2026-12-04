#include "aim/core/playlist_manager.h"

#include <filesystem>
#include <optional>
#include <utility>
#include <vector>

#include "aim/common/files.h"
#include "aim/common/times.h"
#include "aim/core/scenario_manager.h"
#include "aim/core/settings_manager.h"
#include "gmock/gmock.h"
#include "google/protobuf/message.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

using namespace aim;

using ::google::protobuf::Message;
using ::protobuf_matchers::EqualsProto;
using ::testing::AllOf;
using ::testing::ElementsAre;
using ::testing::Eq;
using ::testing::Field;
using ::testing::IsEmpty;
using ::testing::Optional;
using ::testing::Pair;
using ::testing::Property;
using ::testing::StrEq;
using ::testing::UnorderedElementsAre;

ScenarioDef MakeScenario(float value) {
  ScenarioDef def;
  def.mutable_room()->mutable_simple_room()->set_height(value);
  return def;
}

PlaylistItem MakeItem(const std::string& name, int num_plays = 1) {
  PlaylistItem item;
  item.set_scenario(name);
  item.set_num_plays(num_plays);
  return item;
}

auto EqualsProgressItem(PlaylistItem item, int runs_done) {
  return AllOf(Field(&PlaylistItemProgress::item, EqualsProto(item)),
               Field(&PlaylistItemProgress::runs_done, Eq(runs_done)));
}

auto EqualsRunsDone(int runs_done) {
  return AllOf(Field(&PlaylistItemProgress::runs_done, Eq(runs_done)));
}

class PlaylistManagerTest : public ::testing::Test {
 protected:
  std::unique_ptr<ScenarioManager> scenario_manager_;
  std::unique_ptr<PlaylistManager> playlist_manager_;

  void SetUp() override {
    scenario_manager_ = CreateScenarioManager();
    playlist_manager_ = CreatePlaylistManager();
    playlist_manager_->RegisterDependencies(nullptr, scenario_manager_.get());
  }
};

TEST_F(PlaylistManagerTest, GetLevelsPlaylistItems_NoBaseName) {
  PlaylistDef def;
  auto& levels = *def.mutable_levels();

  // No base name
  levels.set_max_level(2);

  std::string playlist_name = "Playlist One";
  playlist_manager_->UpdatePlaylist(playlist_name, def);

  auto playlist = playlist_manager_->GetPlaylist(playlist_name);
  ASSERT_TRUE(playlist.has_value());
  EXPECT_THAT(playlist->items(scenario_manager_.get()), IsEmpty());
}

TEST_F(PlaylistManagerTest, GetLevelsPlaylistItems_CmPer360) {
  PlaylistDef def;
  auto& levels = *def.mutable_levels();

  levels.set_max_level(5);
  levels.set_base_scenario("Base Scenario");

  std::string playlist_name = "Playlist One";
  playlist_manager_->UpdatePlaylist(playlist_name, def);

  auto playlist = playlist_manager_->GetPlaylist("Playlist One 25cm");
  ASSERT_TRUE(playlist.has_value());
  EXPECT_THAT(playlist->name, StrEq("Playlist One 25cm"));
  EXPECT_THAT(playlist->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("Base Scenario L1 25cm")),
                          EqualsProto(MakeItem("Base Scenario L2 25cm")),
                          EqualsProto(MakeItem("Base Scenario L3 25cm")),
                          EqualsProto(MakeItem("Base Scenario L4 25cm")),
                          EqualsProto(MakeItem("Base Scenario L5 25cm"))));
}

TEST_F(PlaylistManagerTest, GetLevelsPlaylistItems) {
  PlaylistDef playlist;
  auto& levels = *playlist.mutable_levels();

  // No base name
  levels.set_max_level(5);
  levels.set_base_scenario("Base Scenario");

  ScenarioDef scenario;
  scenario.mutable_level_overrides()->set_level_offset(20);
  scenario_manager_->UpdateScenario("Base Scenario", scenario);

  playlist_manager_->UpdatePlaylist("P 1", playlist);
  auto p = playlist_manager_->GetPlaylist("P 1");
  ASSERT_TRUE(p.has_value());

  EXPECT_THAT(p->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("Base Scenario L1")),
                          EqualsProto(MakeItem("Base Scenario L2")),
                          EqualsProto(MakeItem("Base Scenario L3")),
                          EqualsProto(MakeItem("Base Scenario L4")),
                          EqualsProto(MakeItem("Base Scenario L5"))));
}

TEST_F(PlaylistManagerTest, GetAutoLevelsPlaylist) {
  ScenarioDef scenario;
  scenario.mutable_level_overrides()->set_level_offset(20);
  scenario_manager_->UpdateScenario("Base Scenario", scenario);

  auto p = playlist_manager_->GetPlaylist("Base Scenario Levels");
  ASSERT_TRUE(p.has_value());

  auto items = p->items(scenario_manager_.get());
  ASSERT_THAT(items.size(), Eq(40));
  EXPECT_THAT(items[0], EqualsProto(MakeItem("Base Scenario L1")));
  EXPECT_THAT(items[1], EqualsProto(MakeItem("Base Scenario L2")));
  EXPECT_THAT(items[39], EqualsProto(MakeItem("Base Scenario L40")));
}

TEST_F(PlaylistManagerTest, GetAutoLevelsPlaylist_WithDynamicSuffix) {
  ScenarioDef scenario;
  scenario.mutable_level_overrides()->set_level_offset(20);
  scenario_manager_->UpdateScenario("Base Scenario", scenario);

  auto p = playlist_manager_->GetPlaylist("Base Scenario 80fov Levels");
  ASSERT_TRUE(p.has_value());

  auto items = p->items(scenario_manager_.get());
  ASSERT_THAT(items.size(), Eq(40));
  EXPECT_THAT(items[0], EqualsProto(MakeItem("Base Scenario L1 80fov")));
  EXPECT_THAT(items[1], EqualsProto(MakeItem("Base Scenario L2 80fov")));
  EXPECT_THAT(items[39], EqualsProto(MakeItem("Base Scenario L40 80fov")));
}

TEST_F(PlaylistManagerTest, GetAutoCm360Playlist) {
  ScenarioDef scenario;
  scenario.mutable_level_overrides()->set_level_offset(20);
  scenario_manager_->UpdateScenario("Base Scenario", scenario);

  auto p = playlist_manager_->GetPlaylist("Base Scenario cm360");
  ASSERT_TRUE(p.has_value());

  auto items = p->items(scenario_manager_.get());
  EXPECT_THAT(items,
              ElementsAre(EqualsProto(MakeItem("Base Scenario 10cm")),
                          EqualsProto(MakeItem("Base Scenario 15cm")),
                          EqualsProto(MakeItem("Base Scenario 20cm")),
                          EqualsProto(MakeItem("Base Scenario 25cm")),
                          EqualsProto(MakeItem("Base Scenario 30cm")),
                          EqualsProto(MakeItem("Base Scenario 35cm")),
                          EqualsProto(MakeItem("Base Scenario 40cm")),
                          EqualsProto(MakeItem("Base Scenario 45cm")),
                          EqualsProto(MakeItem("Base Scenario 50cm")),
                          EqualsProto(MakeItem("Base Scenario 55cm")),
                          EqualsProto(MakeItem("Base Scenario 60cm")),
                          EqualsProto(MakeItem("Base Scenario 65cm")),
                          EqualsProto(MakeItem("Base Scenario 70cm")),
                          EqualsProto(MakeItem("Base Scenario 75cm")),
                          EqualsProto(MakeItem("Base Scenario 80cm")),
                          EqualsProto(MakeItem("Base Scenario 85cm")),
                          EqualsProto(MakeItem("Base Scenario 90cm"))));
}

TEST_F(PlaylistManagerTest, GetInvalidLevelsCm360) {
  ScenarioDef scenario;
  scenario.mutable_level_overrides()->set_level_offset(20);
  scenario_manager_->UpdateScenario("Base Scenario", scenario);

  auto p = playlist_manager_->GetPlaylist("Base Scenario Levels cm360");
  ASSERT_FALSE(p.has_value());
}

TEST_F(PlaylistManagerTest, GetLevelsPlaylistItems_MergePlaylistNameLevel) {
  PlaylistDef playlist;
  auto& levels = *playlist.mutable_levels();

  // No base name
  levels.set_max_level(5);
  levels.set_base_scenario("Base Scenario");

  ScenarioDef scenario;
  scenario.mutable_level_overrides()->set_level_offset(20);
  scenario_manager_->UpdateScenario("Base Scenario", scenario);

  playlist_manager_->UpdatePlaylist("P 1", playlist);
  auto p = playlist_manager_->GetPlaylist("P 1 L2");
  ASSERT_TRUE(p.has_value());

  EXPECT_THAT(p->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("Base Scenario L3")),
                          EqualsProto(MakeItem("Base Scenario L4")),
                          EqualsProto(MakeItem("Base Scenario L5")),
                          EqualsProto(MakeItem("Base Scenario L6")),
                          EqualsProto(MakeItem("Base Scenario L7"))));
}

TEST_F(PlaylistManagerTest, GetLevelsPlaylistItems_MergePlaylistNameLevel_LevelOffset) {
  PlaylistDef playlist;
  *playlist.add_items() = MakeItem("Base Scenario");
  *playlist.add_items() = MakeItem("Base Scenario L2");
  *playlist.add_items() = MakeItem("Other Scenario");
  *playlist.add_items() = MakeItem("Other Scenario L3");

  ScenarioDef scenario;
  scenario.mutable_level_overrides()->set_level_offset(20);
  scenario_manager_->UpdateScenario("Base Scenario", scenario);

  playlist_manager_->UpdatePlaylist("P 1", playlist);
  auto p = playlist_manager_->GetPlaylist("P 1 L2");
  ASSERT_TRUE(p.has_value());

  EXPECT_THAT(p->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("Base Scenario L22")),
                          EqualsProto(MakeItem("Base Scenario L4")),
                          EqualsProto(MakeItem("Other Scenario L2")),
                          EqualsProto(MakeItem("Other Scenario L5"))));
}

TEST_F(PlaylistManagerTest, GetLevelsPlaylistItems_Cm360Suffix) {
  PlaylistDef playlist;
  auto& levels = *playlist.mutable_levels();

  // No base name
  levels.set_max_level(5);
  levels.set_base_scenario("Base Scenario 25cm");

  ScenarioDef scenario;
  scenario.mutable_level_overrides()->set_level_offset(20);
  scenario_manager_->UpdateScenario("Base Scenario", scenario);

  playlist_manager_->UpdatePlaylist("P 1", playlist);
  auto p = playlist_manager_->GetPlaylist("P 1");
  ASSERT_TRUE(p.has_value());

  EXPECT_THAT(p->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("Base Scenario L1 25cm")),
                          EqualsProto(MakeItem("Base Scenario L2 25cm")),
                          EqualsProto(MakeItem("Base Scenario L3 25cm")),
                          EqualsProto(MakeItem("Base Scenario L4 25cm")),
                          EqualsProto(MakeItem("Base Scenario L5 25cm"))));
}

TEST_F(PlaylistManagerTest, GetLevelsPlaylistItems_MultipleSuffix) {
  PlaylistDef playlist;
  auto& levels = *playlist.mutable_levels();

  // No base name
  levels.set_max_level(5);
  levels.set_base_scenario("Base Scenario 120fov 40s 25cm");

  ScenarioDef scenario;
  scenario.mutable_level_overrides()->set_level_offset(20);
  scenario_manager_->UpdateScenario("Base Scenario", scenario);

  playlist_manager_->UpdatePlaylist("P 1", playlist);
  auto p = playlist_manager_->GetPlaylist("P 1");
  ASSERT_TRUE(p.has_value());

  EXPECT_THAT(p->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("Base Scenario L1 120fov 40s 25cm")),
                          EqualsProto(MakeItem("Base Scenario L2 120fov 40s 25cm")),
                          EqualsProto(MakeItem("Base Scenario L3 120fov 40s 25cm")),
                          EqualsProto(MakeItem("Base Scenario L4 120fov 40s 25cm")),
                          EqualsProto(MakeItem("Base Scenario L5 120fov 40s 25cm"))));
}

TEST_F(PlaylistManagerTest, PlaylistRun_IncrementRunDone) {
  PlaylistDef def;
  auto item1 = MakeItem("S1", 1);
  auto item2 = MakeItem("S2", 2);
  auto item3 = MakeItem("S3", 3);
  *def.add_items() = item1;
  *def.add_items() = item2;
  *def.add_items() = item3;

  std::string playlist = "Playlist One";

  playlist_manager_->UpdatePlaylist(playlist, def);

  auto run = playlist_manager_->GetRun(playlist);
  ASSERT_TRUE(run);
  EXPECT_THAT(run->progress_list.size(), Eq(3));
  EXPECT_THAT(run->current_index, Eq(-1));

  EXPECT_THAT(run->progress_list,
              ElementsAre(EqualsProgressItem(item1, 0),
                          EqualsProgressItem(item2, 0),
                          EqualsProgressItem(item3, 0)));

  run->IncrementRunDone("S1");
  EXPECT_THAT(run->progress_list,
              ElementsAre(EqualsProgressItem(item1, 1),
                          EqualsProgressItem(item2, 0),
                          EqualsProgressItem(item3, 0)));
  EXPECT_THAT(run->current_index, Eq(0));

  run->IncrementRunDone("S1");
  EXPECT_THAT(run->progress_list,
              ElementsAre(EqualsProgressItem(item1, 2),
                          EqualsProgressItem(item2, 0),
                          EqualsProgressItem(item3, 0)));
  EXPECT_THAT(run->current_index, Eq(0));

  run->IncrementRunDone("S2");
  EXPECT_THAT(run->current_index, Eq(1));
  run->IncrementRunDone("S3");
  EXPECT_THAT(run->current_index, Eq(2));
  run->IncrementRunDone("S3");
  run->IncrementRunDone("S1");
  EXPECT_THAT(run->current_index, Eq(0));

  EXPECT_THAT(run->progress_list,
              ElementsAre(EqualsProgressItem(item1, 3),
                          EqualsProgressItem(item2, 1),
                          EqualsProgressItem(item3, 2)));

  run->IncrementRunDone("invalid");
  EXPECT_THAT(run->progress_list,
              ElementsAre(EqualsProgressItem(item1, 3),
                          EqualsProgressItem(item2, 1),
                          EqualsProgressItem(item3, 2)));
}

TEST_F(PlaylistManagerTest, PlaylistRun_IncrementRunDone_MultipleOfSameScenario) {
  PlaylistDef def;
  auto item1 = MakeItem("S1", 1);
  auto item2 = MakeItem("S2", 2);
  auto item3 = MakeItem("S3", 3);
  auto item1_2 = MakeItem("S1", 2);
  auto item3_2 = MakeItem("S3", 1);
  *def.add_items() = item1;
  *def.add_items() = item2;
  *def.add_items() = item3;
  *def.add_items() = item1_2;
  *def.add_items() = item3_2;

  std::string playlist = "Playlist One";

  playlist_manager_->UpdatePlaylist(playlist, def);

  auto run = playlist_manager_->GetRun(playlist);
  ASSERT_TRUE(run);

  run->IncrementRunDone("S1");
  EXPECT_THAT(run->current_index, Eq(0));
  run->IncrementRunDone("S1");
  EXPECT_THAT(run->current_index, Eq(3));
  EXPECT_THAT(run->progress_list,
              ElementsAre(EqualsProgressItem(item1, 1),
                          EqualsProgressItem(item2, 0),
                          EqualsProgressItem(item3, 0),
                          EqualsProgressItem(item1_2, 1),
                          EqualsProgressItem(item3_2, 0)));

  run->IncrementRunDone("S1");
  run->IncrementRunDone("S1");
  run->IncrementRunDone("S1");
  run->IncrementRunDone("S1");
  EXPECT_THAT(run->current_index, Eq(3));
  EXPECT_THAT(run->progress_list,
              ElementsAre(EqualsProgressItem(item1, 1),
                          EqualsProgressItem(item2, 0),
                          EqualsProgressItem(item3, 0),
                          EqualsProgressItem(item1_2, 5),
                          EqualsProgressItem(item3_2, 0)));

  run->IncrementRunDone("S3");
  EXPECT_THAT(run->current_index, Eq(4));
  EXPECT_THAT(run->progress_list,
              ElementsAre(EqualsProgressItem(item1, 1),
                          EqualsProgressItem(item2, 0),
                          EqualsProgressItem(item3, 0),
                          EqualsProgressItem(item1_2, 5),
                          EqualsProgressItem(item3_2, 1)));

  run->IncrementRunDone("S3");
  EXPECT_THAT(run->current_index, Eq(2));
  EXPECT_THAT(run->progress_list,
              ElementsAre(EqualsProgressItem(item1, 1),
                          EqualsProgressItem(item2, 0),
                          EqualsProgressItem(item3, 1),
                          EqualsProgressItem(item1_2, 5),
                          EqualsProgressItem(item3_2, 1)));

  run->IncrementRunDone("S3");
  run->IncrementRunDone("S3");
  run->IncrementRunDone("S3");
  EXPECT_THAT(run->current_index, Eq(2));
  EXPECT_THAT(run->progress_list,
              ElementsAre(EqualsProgressItem(item1, 1),
                          EqualsProgressItem(item2, 0),
                          EqualsProgressItem(item3, 4),
                          EqualsProgressItem(item1_2, 5),
                          EqualsProgressItem(item3_2, 1)));
}

TEST_F(PlaylistManagerTest, PlaylistRun_Next) {
  PlaylistDef def;
  auto item1 = MakeItem("S1", 1);
  auto item2 = MakeItem("S2", 2);
  auto item3 = MakeItem("S3", 3);

  *def.add_items() = item1;
  *def.add_items() = item2;
  *def.add_items() = item3;

  std::string playlist = "Playlist One";

  playlist_manager_->UpdatePlaylist(playlist, def);

  auto run = playlist_manager_->GetRun(playlist);
  ASSERT_TRUE(run);

  EXPECT_THAT(run->Next(), Optional(StrEq("S1")));
  run->IncrementRunDone("S1");
  EXPECT_THAT(run->Next(), Optional(StrEq("S2")));
  run->IncrementRunDone("S2");
  EXPECT_THAT(run->Next(), Optional(StrEq("S2")));
  run->IncrementRunDone("S2");
  EXPECT_THAT(run->Next(), Optional(StrEq("S3")));
  run->IncrementRunDone("S2");
  EXPECT_THAT(run->Next(), Optional(StrEq("S3")));
  run->IncrementRunDone("S1");
  EXPECT_THAT(run->Next(), Optional(StrEq("S3")));
  run->IncrementRunDone("S3");
  EXPECT_THAT(run->Next(), Optional(StrEq("S3")));
  run->IncrementRunDone("S3");
  EXPECT_THAT(run->Next(), Optional(StrEq("S3")));
  run->IncrementRunDone("S3");
  EXPECT_THAT(run->Next(), Optional(StrEq("S3")));

  // All runs done.
  run->IncrementRunDone("S3");
  EXPECT_THAT(run->Next(), Optional(StrEq("S3")));
  run->IncrementRunDone("S2");
  EXPECT_THAT(run->Next(), Optional(StrEq("S2")));
}

TEST_F(PlaylistManagerTest, CopyBasicPlaylist) {
  ScenarioDef scenario_def1 = MakeScenario(1);
  ScenarioDef scenario_def2 = MakeScenario(1);
  ScenarioDef scenario_def3 = MakeScenario(1);

  scenario_manager_->UpdateScenario("B S1", scenario_def1);
  scenario_manager_->UpdateScenario("B S2", scenario_def2);
  scenario_manager_->UpdateScenario("B S3", scenario_def3);

  PlaylistDef def;
  auto item1 = MakeItem("B S1", 1);
  auto item2 = MakeItem("B S2", 2);
  auto item3 = MakeItem("B S3", 3);

  *def.add_items() = item1;
  *def.add_items() = item2;
  *def.add_items() = item3;

  playlist_manager_->RegisterDependencies(nullptr, scenario_manager_.get());
  playlist_manager_->UpdatePlaylist("B P1", def);

  CopyPlaylistOptions opts;
  EXPECT_THAT(playlist_manager_->CopyPlaylist("B P1", "B P2", opts), Optional(StrEq("B P2")));

  auto playlist1 = playlist_manager_->GetPlaylist("B P1");
  auto playlist2 = playlist_manager_->GetPlaylist("B P2");
  ASSERT_TRUE(playlist1.has_value());
  ASSERT_TRUE(playlist2.has_value());

  ASSERT_THAT(playlist2->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(item1), EqualsProto(item2), EqualsProto(item3)));

  // Creates playlist with non conflicting new name
  EXPECT_THAT(playlist_manager_->CopyPlaylist("B P1", "B P2", opts), Optional(StrEq("B P2 (1)")));

  auto playlist2_dup = playlist_manager_->GetPlaylist("B P2 (1)");
  ASSERT_TRUE(playlist2_dup.has_value());

  ASSERT_THAT(playlist2_dup->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(item1), EqualsProto(item2), EqualsProto(item3)));

  opts.deep_copy = true;
  EXPECT_THAT(playlist_manager_->CopyPlaylist("B P1", "B P3", opts), Optional(StrEq("B P3")));

  auto playlist3 = playlist_manager_->GetPlaylist("B P3");
  ASSERT_THAT(playlist3->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("B S1 (1)", 1)),
                          EqualsProto(MakeItem("B S2 (1)", 2)),
                          EqualsProto(MakeItem("B S3 (1)", 3))));
}

TEST_F(PlaylistManagerTest, CopyPlaylist_DeepCopy_ToNewBundle) {
  ScenarioDef scenario_def1 = MakeScenario(1);
  ScenarioDef scenario_def2 = MakeScenario(1);
  ScenarioDef scenario_def3 = MakeScenario(1);

  scenario_manager_->UpdateScenario("B S1", scenario_def1);
  scenario_manager_->UpdateScenario("B S2", scenario_def2);
  scenario_manager_->UpdateScenario("B S3", scenario_def3);

  PlaylistDef def;
  auto item1 = MakeItem("B S1", 1);
  auto item2 = MakeItem("B S2", 2);
  auto item3 = MakeItem("B S3", 3);
  auto item4 = MakeItem("B S3", 2);

  *def.add_items() = item1;
  *def.add_items() = item2;
  *def.add_items() = item3;
  *def.add_items() = item4;

  playlist_manager_->UpdatePlaylist("B P1", def);

  CopyPlaylistOptions opts;
  opts.deep_copy = true;
  EXPECT_THAT(playlist_manager_->CopyPlaylist("B P1", "B2 P2", opts), Optional(StrEq("B2 P2")));

  auto playlist1 = playlist_manager_->GetPlaylist("B P1");
  auto playlist2 = playlist_manager_->GetPlaylist("B2 P2");
  ASSERT_TRUE(playlist1.has_value());
  ASSERT_TRUE(playlist2.has_value());

  ASSERT_THAT(playlist2->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("B2 S1", 1)),
                          EqualsProto(MakeItem("B2 S2", 2)),
                          EqualsProto(MakeItem("B2 S3", 3)),
                          EqualsProto(MakeItem("B2 S3", 2))));
}

TEST_F(PlaylistManagerTest, CopyPlaylist_DeepCopy_NewUniqueNames) {
  ScenarioDef scenario_def1 = MakeScenario(1);
  ScenarioDef scenario_def2 = MakeScenario(1);
  ScenarioDef scenario_def3 = MakeScenario(1);

  scenario_manager_->UpdateScenario("B S1", scenario_def1);
  scenario_manager_->UpdateScenario("B S2", scenario_def2);
  scenario_manager_->UpdateScenario("B S3", scenario_def3);

  PlaylistDef def;
  auto item1 = MakeItem("B S1", 1);
  auto item2 = MakeItem("B S2", 2);
  auto item3 = MakeItem("B S3", 3);
  auto item4 = MakeItem("B S3", 2);

  *def.add_items() = item1;
  *def.add_items() = item2;
  *def.add_items() = item3;
  *def.add_items() = item4;

  playlist_manager_->UpdatePlaylist("B P1", def);

  CopyPlaylistOptions opts;
  opts.deep_copy = true;
  EXPECT_THAT(playlist_manager_->CopyPlaylist("B P1", "B P2", opts), Optional(StrEq("B P2")));

  auto playlist1 = playlist_manager_->GetPlaylist("B P1");
  auto playlist2 = playlist_manager_->GetPlaylist("B P2");
  ASSERT_TRUE(playlist1.has_value());
  ASSERT_TRUE(playlist2.has_value());

  ASSERT_THAT(playlist2->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("B S1 (1)", 1)),
                          EqualsProto(MakeItem("B S2 (1)", 2)),
                          EqualsProto(MakeItem("B S3 (1)", 3)),
                          EqualsProto(MakeItem("B S3 (1)", 2))));
}

TEST_F(PlaylistManagerTest, RenameScenarioInAllPlaylists_BaseName) {
  auto item1 = MakeItem("B S1", 1);
  auto item2 = MakeItem("B S2", 1);
  auto item3 = MakeItem("B S3", 1);
  auto item4 = MakeItem("B S3", 1);

  auto item2_cm = MakeItem("B S2 35cm", 1);

  {
    PlaylistDef def;
    *def.add_items() = item1;
    *def.add_items() = item2;
    *def.add_items() = item3;
    *def.add_items() = item4;
    playlist_manager_->UpdatePlaylist("B P1", def);
  }

  {
    PlaylistDef def;
    *def.add_items() = item1;
    *def.add_items() = item2_cm;
    *def.add_items() = item3;
    *def.add_items() = item4;
    playlist_manager_->UpdatePlaylist("B P2", def);
  }

  playlist_manager_->RenameScenarioInAllPlaylists("B S1 25cm", "B S1 New 24cm");

  auto playlist1 = playlist_manager_->GetPlaylist("B P1");
  auto playlist2 = playlist_manager_->GetPlaylist("B P2");
  ASSERT_TRUE(playlist1.has_value());
  ASSERT_TRUE(playlist2.has_value());

  ASSERT_THAT(playlist1->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("B S1 New")),
                          EqualsProto(item2),
                          EqualsProto(item3),
                          EqualsProto(item4)));
  ASSERT_THAT(playlist2->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("B S1 New")),
                          EqualsProto(item2_cm),
                          EqualsProto(item3),
                          EqualsProto(item4)));

  playlist_manager_->RenameScenarioInAllPlaylists("B S2", "B NewS2");

  playlist1 = playlist_manager_->GetPlaylist("B P1");
  playlist2 = playlist_manager_->GetPlaylist("B P2");
  ASSERT_TRUE(playlist1.has_value());
  ASSERT_TRUE(playlist2.has_value());

  ASSERT_THAT(playlist1->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("B S1 New")),
                          EqualsProto(MakeItem("B NewS2")),
                          EqualsProto(item3),
                          EqualsProto(item4)));
  ASSERT_THAT(playlist2->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("B S1 New")),
                          EqualsProto(MakeItem("B NewS2 35cm")),
                          EqualsProto(item3),
                          EqualsProto(item4)));
}

TEST_F(PlaylistManagerTest, CopyPlaylist_DeepCopy_WithDynamicSuffixScenarios) {
  scenario_manager_->UpdateScenario("B S1", MakeScenario(10));
  scenario_manager_->UpdateScenario("B S2", MakeScenario(20));

  PlaylistDef def;
  *def.add_items() = MakeItem("B S1 35cm", 1);
  *def.add_items() = MakeItem("B S1 L3", 2);
  *def.add_items() = MakeItem("B S2 80fov", 1);
  playlist_manager_->UpdatePlaylist("B P1", def);

  CopyPlaylistOptions opts;
  opts.deep_copy = true;
  EXPECT_THAT(playlist_manager_->CopyPlaylist("B P1", "B2 P2", opts), Optional(StrEq("B2 P2")));

  auto playlist2 = playlist_manager_->GetPlaylist("B2 P2");
  ASSERT_TRUE(playlist2.has_value());
  EXPECT_THAT(playlist2->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("B2 S1 35cm", 1)),
                          EqualsProto(MakeItem("B2 S1 L3", 2)),
                          EqualsProto(MakeItem("B2 S2 80fov", 1))));

  // Base scenarios should be saved without dynamic suffixes and all copied items must resolve.
  EXPECT_TRUE(scenario_manager_->GetScenario("B2 S1").has_value());
  EXPECT_TRUE(scenario_manager_->GetScenario("B2 S2").has_value());
  EXPECT_TRUE(scenario_manager_->GetScenario("B2 S1 35cm").has_value());
  EXPECT_TRUE(scenario_manager_->GetScenario("B2 S1 L3").has_value());
  EXPECT_TRUE(scenario_manager_->GetScenario("B2 S2 80fov").has_value());
}

TEST_F(PlaylistManagerTest, CopyPlaylist_DeepCopy_LevelsPlaylistWithDynamicSuffix) {
  scenario_manager_->UpdateScenario("B S1", MakeScenario(10));

  PlaylistDef def;
  def.mutable_levels()->set_base_scenario("B S1 25cm");
  def.mutable_levels()->set_max_level(3);
  playlist_manager_->UpdatePlaylist("B LevelsP1", def);

  CopyPlaylistOptions opts;
  opts.deep_copy = true;
  EXPECT_THAT(playlist_manager_->CopyPlaylist("B LevelsP1", "B2 LevelsP2", opts),
              Optional(StrEq("B2 LevelsP2")));

  auto playlist2 = playlist_manager_->GetPlaylist("B2 LevelsP2");
  ASSERT_TRUE(playlist2.has_value());
  EXPECT_EQ(playlist2->def().levels().base_scenario(), "B2 S1 25cm");
  EXPECT_TRUE(scenario_manager_->GetScenario("B2 S1").has_value());
}

TEST_F(PlaylistManagerTest, RenamePlaylist_MissingOldNameReturnsFalseAndDoesNotNotifyListeners) {
  int listener_calls = 0;
  playlist_manager_->RegisterRenameListener(
      [&](const std::string&, const std::string&) { ++listener_calls; });
  playlist_manager_->ClearDirtyBundles();

  EXPECT_FALSE(playlist_manager_->RenamePlaylist("B Missing", "B New"));
  EXPECT_EQ(listener_calls, 0);
  EXPECT_THAT(playlist_manager_->GetDirtyBundles(), IsEmpty());
}

TEST_F(PlaylistManagerTest, DeletePlaylistClearsRunListsAndMarksDirty) {
  PlaylistDef def;
  *def.add_items() = MakeItem("B S1", 2);
  playlist_manager_->UpdatePlaylist("B P1", def);
  playlist_manager_->UpdatePlaylist("B P2", def);

  EXPECT_THAT(*playlist_manager_->playlist_names(), ElementsAre("B P1", "B P2"));
  EXPECT_THAT(*playlist_manager_->playlist_guide_names(), ElementsAre("B P1 cm360", "B P2 cm360"));
  EXPECT_THAT(playlist_manager_->GetAllRelativeNamesInBundle("B"), ElementsAre("P1", "P2"));

  auto run = playlist_manager_->GetRun("B P1");
  ASSERT_NE(run, nullptr);
  run->IncrementRunDone("B S1");

  playlist_manager_->ClearDirtyBundles();
  EXPECT_TRUE(playlist_manager_->DeletePlaylist("B P1"));
  EXPECT_FALSE(playlist_manager_->GetPlaylist("B P1").has_value());
  EXPECT_EQ(playlist_manager_->GetRun("B P1"), nullptr);
  EXPECT_THAT(*playlist_manager_->playlist_names(), ElementsAre("B P2"));
  EXPECT_THAT(*playlist_manager_->playlist_guide_names(), ElementsAre("B P2 cm360"));
  EXPECT_THAT(playlist_manager_->GetDirtyBundles(), ElementsAre("B"));
}

TEST_F(PlaylistManagerTest, RenamePlaylistMigratesRunUpdatesCurrentListenersAndChecksCollisions) {
  PlaylistDef def;
  *def.add_items() = MakeItem("B1 S1", 2);
  playlist_manager_->UpdatePlaylist("B1 P1", def);
  playlist_manager_->UpdatePlaylist("B1 Existing", def);

  playlist_manager_->SetCurrentPlaylist("B1 P1");
  auto run = playlist_manager_->GetCurrentRun();
  ASSERT_NE(run, nullptr);
  run->IncrementRunDone("B1 S1");

  std::vector<std::pair<std::string, std::string>> listener_events;
  playlist_manager_->RegisterRenameListener(
      [&](const std::string& old_name, const std::string& new_name) {
        listener_events.emplace_back(old_name, new_name);
      });
  playlist_manager_->ClearDirtyBundles();

  EXPECT_FALSE(playlist_manager_->RenamePlaylist("B1 P1", "B1 P1"));
  EXPECT_FALSE(playlist_manager_->RenamePlaylist("B1 P1", "B1 Existing"));
  EXPECT_THAT(listener_events, IsEmpty());
  EXPECT_THAT(playlist_manager_->GetDirtyBundles(), IsEmpty());

  ASSERT_TRUE(playlist_manager_->RenamePlaylist("B1 P1", "B2 P1Renamed"));
  EXPECT_FALSE(playlist_manager_->GetPlaylist("B1 P1").has_value());
  EXPECT_TRUE(playlist_manager_->GetPlaylist("B2 P1Renamed").has_value());
  EXPECT_EQ(playlist_manager_->current_playlist_name(), "B2 P1Renamed");
  EXPECT_THAT(listener_events, ElementsAre(Pair("B1 P1", "B2 P1Renamed")));
  EXPECT_THAT(playlist_manager_->GetDirtyBundles(), UnorderedElementsAre("B1", "B2"));

  // Existing run should have migrated with preserved progress.
  auto migrated_run = playlist_manager_->GetCurrentRun();
  ASSERT_EQ(migrated_run, run);
  EXPECT_EQ(migrated_run->playlist.name, "B2 P1Renamed");
  ASSERT_EQ(migrated_run->progress_list.size(), 1u);
  EXPECT_EQ(migrated_run->progress_list[0].runs_done, 1);
}

TEST_F(PlaylistManagerTest, FindPlaylistsContainingScenarioHandlesItemsLevelsAndSuffixes) {
  PlaylistDef p1;
  *p1.add_items() = MakeItem("B S1 25cm", 1);
  *p1.add_items() = MakeItem("B S2", 1);
  playlist_manager_->UpdatePlaylist("B P1", p1);

  PlaylistDef p2;
  p2.mutable_levels()->set_base_scenario("B S1 40s");
  p2.mutable_levels()->set_max_level(3);
  playlist_manager_->UpdatePlaylist("B P2", p2);

  PlaylistDef p3;
  *p3.add_items() = MakeItem("B S3", 1);
  playlist_manager_->UpdatePlaylist("B P3", p3);

  EXPECT_THAT(playlist_manager_->FindPlaylistsContainingScenario("B S1"),
              UnorderedElementsAre("B P1", "B P2"));
  EXPECT_THAT(playlist_manager_->FindPlaylistsContainingScenario("B S1 L4 30cm"),
              UnorderedElementsAre("B P1", "B P2"));
  EXPECT_THAT(playlist_manager_->FindPlaylistsContainingScenario("B S2"), ElementsAre("B P1"));
  EXPECT_THAT(playlist_manager_->FindPlaylistsContainingScenario("B Missing"), IsEmpty());
}

TEST_F(PlaylistManagerTest, RenameScenarioInAllPlaylistsUpdatesLevelsAndActiveRun) {
  PlaylistDef regular;
  *regular.add_items() = MakeItem("B1 S1", 2);
  *regular.add_items() = MakeItem("B1 S2", 1);
  playlist_manager_->UpdatePlaylist("B1 Regular", regular);

  PlaylistDef levels;
  levels.mutable_levels()->set_base_scenario("B1 S1 25cm");
  levels.mutable_levels()->set_max_level(2);
  playlist_manager_->UpdatePlaylist("B2 LevelsPlaylist", levels);

  auto run = playlist_manager_->GetRun("B1 Regular");
  ASSERT_NE(run, nullptr);
  run->IncrementRunDone("B1 S2");

  playlist_manager_->ClearDirtyBundles();
  playlist_manager_->RenameScenarioInAllPlaylists("B1 S1", "B3 S1New");

  EXPECT_THAT(playlist_manager_->GetDirtyBundles(), UnorderedElementsAre("B1", "B2"));

  auto updated_levels = playlist_manager_->GetPlaylist("B2 LevelsPlaylist");
  ASSERT_TRUE(updated_levels.has_value());
  EXPECT_EQ(updated_levels->def().levels().base_scenario(), "B3 S1New 25cm");

  // Active run should reflect the renamed scenario while preserving unrelated item progress.
  ASSERT_EQ(run->progress_list.size(), 2u);
  EXPECT_EQ(run->progress_list[0].item.scenario(), "B3 S1New");
  EXPECT_EQ(run->progress_list[0].runs_done, 0);
  EXPECT_EQ(run->progress_list[1].item.scenario(), "B1 S2");
  EXPECT_EQ(run->progress_list[1].runs_done, 1);
}

TEST_F(PlaylistManagerTest, AddScenarioToPlaylistHandlesDynamicSuffixMissingAndLevels) {
  PlaylistDef regular;
  *regular.add_items() = MakeItem("B S1", 1);
  playlist_manager_->UpdatePlaylist("B Regular", regular);

  PlaylistDef levels;
  levels.mutable_levels()->set_base_scenario("B S1");
  levels.mutable_levels()->set_max_level(2);
  playlist_manager_->UpdatePlaylist("B LevelsPlaylist", levels);

  auto dynamic_run = playlist_manager_->GetRun("B Regular 25cm");
  ASSERT_NE(dynamic_run, nullptr);
  dynamic_run->IncrementRunDone("B S1 25cm");

  playlist_manager_->ClearDirtyBundles();

  // Adding to a missing or levels playlist is a safe no-op.
  playlist_manager_->AddScenarioToPlaylist("B Missing", "B S2");
  playlist_manager_->AddScenarioToPlaylist("B LevelsPlaylist", "B S2");
  EXPECT_THAT(playlist_manager_->GetDirtyBundles(), IsEmpty());
  EXPECT_EQ(playlist_manager_->GetPlaylist("B LevelsPlaylist")->def().items_size(), 0);

  // Adding via a dynamic playlist name modifies the base playlist and updates dynamic runs.
  playlist_manager_->AddScenarioToPlaylist("B Regular 25cm", "B S2");
  EXPECT_THAT(playlist_manager_->GetDirtyBundles(), ElementsAre("B"));
  auto updated = playlist_manager_->GetPlaylist("B Regular");
  ASSERT_TRUE(updated.has_value());
  EXPECT_THAT(updated->def().items(),
              ElementsAre(EqualsProto(MakeItem("B S1", 1)), EqualsProto(MakeItem("B S2", 1))));

  ASSERT_EQ(dynamic_run->progress_list.size(), 2u);
  EXPECT_EQ(dynamic_run->progress_list[0].item.scenario(), "B S1 25cm");
  EXPECT_EQ(dynamic_run->progress_list[0].runs_done, 1);
  EXPECT_EQ(dynamic_run->progress_list[1].item.scenario(), "B S2 25cm");
  EXPECT_EQ(dynamic_run->progress_list[1].runs_done, 0);
}

TEST_F(PlaylistManagerTest, UpdatePlaylistNormalizesNamesAndPreservesRunProgress) {
  PlaylistDef initial;
  *initial.add_items() = MakeItem("B S1 25cm L2", 2);
  *initial.add_items() = MakeItem("B S1 25cm L2", 3);
  *initial.add_items() = MakeItem("B S2", 1);
  playlist_manager_->UpdatePlaylist("B P1", initial);

  auto loaded = playlist_manager_->GetPlaylist("B P1");
  ASSERT_TRUE(loaded.has_value());
  EXPECT_EQ(loaded->def().items(0).scenario(), "B S1 L2 25cm");

  auto run = playlist_manager_->GetRun("B P1");
  ASSERT_NE(run, nullptr);
  run->IncrementRunDone("B S1 L2 25cm");
  run->IncrementRunDone("B S1 L2 25cm");
  run->IncrementRunDone("B S1 L2 25cm");  // Goes to second duplicate entry.

  // Re-order and add an item; per-occurrence runs_done should be preserved in order.
  PlaylistDef updated;
  *updated.add_items() = MakeItem("B S3", 1);
  *updated.add_items() = MakeItem("B S1 L2 25cm", 2);
  *updated.add_items() = MakeItem("B S1 L2 25cm", 3);
  playlist_manager_->UpdatePlaylist("B P1", updated);

  EXPECT_THAT(run->progress_list,
              ElementsAre(EqualsProgressItem(MakeItem("B S3", 1), 0),
                          EqualsProgressItem(MakeItem("B S1 L2 25cm", 2), 2),
                          EqualsProgressItem(MakeItem("B S1 L2 25cm", 3), 1)));
}

TEST_F(PlaylistManagerTest, CurrentPlaylistAndRunLifecycleAndShuffle) {
  EXPECT_EQ(playlist_manager_->GetCurrentRun(), nullptr);
  EXPECT_EQ(playlist_manager_->GetRun("B Missing"), nullptr);

  PlaylistDef empty_def;
  playlist_manager_->UpdatePlaylist("B Empty", empty_def);
  auto empty_run = playlist_manager_->GetRun("B Empty");
  ASSERT_NE(empty_run, nullptr);
  EXPECT_EQ(empty_run->Next(), std::nullopt);
  EXPECT_EQ(empty_run->NextIndex(), std::nullopt);

  PlaylistDef def;
  for (int i = 1; i <= 8; ++i) {
    *def.add_items() = MakeItem(std::format("B S{}", i), 1);
  }
  playlist_manager_->UpdatePlaylist("B P1", def);
  playlist_manager_->SetCurrentPlaylist("B P1");

  auto run = playlist_manager_->GetCurrentRun();
  ASSERT_NE(run, nullptr);
  EXPECT_EQ(playlist_manager_->GetRun("B P1"), run);

  Random rand;
  rand.random_generator()->seed(12345);
  std::vector<std::string> before;
  for (const auto& p : run->progress_list) {
    before.push_back(p.item.scenario());
  }
  run->Shuffle(rand);
  std::vector<std::string> after;
  for (const auto& p : run->progress_list) {
    after.push_back(p.item.scenario());
  }
  EXPECT_NE(before, after);
  EXPECT_THAT(after,
              UnorderedElementsAre("B S1", "B S2", "B S3", "B S4", "B S5", "B S6", "B S7", "B S8"));

  // ClearRun removes cached run so next GetRun creates a fresh one.
  playlist_manager_->ClearRun("B P1");
  auto fresh_run = playlist_manager_->GetRun("B P1");
  ASSERT_NE(fresh_run, nullptr);
  EXPECT_NE(fresh_run, run);
}

TEST_F(PlaylistManagerTest, TargetScoreOverrideAndGetTargetScore) {
  ScenarioDef scenario;
  scenario.mutable_score_targets()->set_target_score(100.0f);

  // Null run uses scenario target score.
  EXPECT_FLOAT_EQ(GetTargetScore("B S1 L1", scenario, nullptr), 100.0f);

  // Regular (non-levels) playlist never overrides target score.
  PlaylistDef regular;
  *regular.add_items() = MakeItem("B S1", 1);
  playlist_manager_->UpdatePlaylist("B Regular", regular);
  auto regular_run = playlist_manager_->GetRun("B Regular");
  EXPECT_EQ(regular_run->GetTargetScoreOverride("B S1"), std::nullopt);
  EXPECT_FLOAT_EQ(GetTargetScore("B S1", scenario, regular_run), 100.0f);

  // Levels playlist with target_score <= 0 does not override.
  PlaylistDef levels_no_target;
  levels_no_target.mutable_levels()->set_base_scenario("B S1 25cm");
  levels_no_target.mutable_levels()->set_max_level(3);
  playlist_manager_->UpdatePlaylist("B LevelsNoTarget", levels_no_target);
  auto no_target_run = playlist_manager_->GetRun("B LevelsNoTarget");
  EXPECT_EQ(no_target_run->GetTargetScoreOverride("B S1 L2 25cm"), std::nullopt);

  // Levels playlist with target_score > 0 overrides matching scenario (ignoring level), not others.
  PlaylistDef levels_with_target;
  levels_with_target.mutable_levels()->set_base_scenario("B S1 25cm");
  levels_with_target.mutable_levels()->set_max_level(3);
  levels_with_target.mutable_levels()->set_target_score(250.0f);
  playlist_manager_->UpdatePlaylist("B LevelsTarget", levels_with_target);
  auto target_run = playlist_manager_->GetRun("B LevelsTarget");

  EXPECT_THAT(target_run->GetTargetScoreOverride("B S1 L2 25cm"), Optional(Eq(250.0f)));
  EXPECT_THAT(target_run->GetTargetScoreOverride("B S1 L99 25cm"), Optional(Eq(250.0f)));
  EXPECT_EQ(target_run->GetTargetScoreOverride("B S1 L2 35cm"), std::nullopt);
  EXPECT_EQ(target_run->GetTargetScoreOverride("B Other L2 25cm"), std::nullopt);

  EXPECT_FLOAT_EQ(GetTargetScore("B S1 L2 25cm", scenario, target_run), 250.0f);
  EXPECT_FLOAT_EQ(GetTargetScore("B Other L2 25cm", scenario, target_run), 100.0f);
}

TEST_F(PlaylistManagerTest, CopyPlaylistOptionsAsReferencesPrefixesInternalRefsAndMissingSource) {
  CopyPlaylistOptions opts;
  EXPECT_EQ(playlist_manager_->CopyPlaylist("B Missing", "B Dest", opts), std::nullopt);

  scenario_manager_->UpdateScenario("B Old Base", MakeScenario(10));

  ScenarioDef ref_to_base;
  ref_to_base.mutable_reference_def()->set_scenario_name("B Old Base L2");
  scenario_manager_->UpdateScenario("B Old Variant", ref_to_base);

  PlaylistDef def;
  *def.add_items() = MakeItem("B Old Base", 1);
  *def.add_items() = MakeItem("B Old Variant", 2);
  playlist_manager_->UpdatePlaylist("B Source", def);

  // 1. Shallow copy of dynamic-suffix playlist bakes suffixes into copied playlist items.
  CopyPlaylistOptions shallow_opts;
  EXPECT_THAT(playlist_manager_->CopyPlaylist("B Source 25cm", "B2 Baked", shallow_opts),
              Optional(StrEq("B2 Baked")));
  auto baked = playlist_manager_->GetPlaylist("B2 Baked");
  ASSERT_TRUE(baked.has_value());
  EXPECT_THAT(baked->def().items(),
              ElementsAre(EqualsProto(MakeItem("B Old Base 25cm", 1)),
                          EqualsProto(MakeItem("B Old Variant 25cm", 2))));

  // 2. Deep copy with remove_prefix + add_prefix updates internal references between copied
  // scenarios.
  CopyPlaylistOptions deep_opts;
  deep_opts.deep_copy = true;
  deep_opts.remove_prefix = "Old";
  deep_opts.add_prefix = "New";
  EXPECT_THAT(playlist_manager_->CopyPlaylist("B Source", "B2 Deep", deep_opts),
              Optional(StrEq("B2 Deep")));
  auto deep = playlist_manager_->GetPlaylist("B2 Deep");
  ASSERT_TRUE(deep.has_value());
  EXPECT_THAT(deep->def().items(),
              ElementsAre(EqualsProto(MakeItem("B2 New Base", 1)),
                          EqualsProto(MakeItem("B2 New Variant", 2))));
  auto copied_variant = scenario_manager_->GetScenario("B2 New Variant");
  ASSERT_TRUE(copied_variant.has_value());
  EXPECT_EQ(copied_variant->unevaluated_def.reference_def().scenario_name(), "B2 New Base L2");

  // 3. Deep copy with as_references creates reference scenarios pointing to the originals.
  CopyPlaylistOptions ref_opts;
  ref_opts.deep_copy = true;
  ref_opts.as_references = true;
  EXPECT_THAT(playlist_manager_->CopyPlaylist("B Source", "B3 RefCopy", ref_opts),
              Optional(StrEq("B3 RefCopy")));
  auto ref_base = scenario_manager_->GetScenario("B3 Old Base");
  ASSERT_TRUE(ref_base.has_value());
  EXPECT_EQ(ref_base->unevaluated_def.reference_def().scenario_name(), "B Old Base");
  auto ref_variant = scenario_manager_->GetScenario("B3 Old Variant");
  ASSERT_TRUE(ref_variant.has_value());
  EXPECT_EQ(ref_variant->unevaluated_def.reference_def().scenario_name(), "B Old Variant");
}

TEST_F(PlaylistManagerTest, LevelsPlaylistCustomStepMinNumPlaysAndCap) {
  PlaylistDef def;
  auto* levels = def.mutable_levels();
  levels->set_base_scenario("B S1");
  levels->set_min_level(2.0f);
  levels->set_max_level(3.0f);
  levels->set_level_step(0.5f);
  levels->set_num_plays_per_level(3);
  playlist_manager_->UpdatePlaylist("B CustomLevels", def);

  auto p = playlist_manager_->GetPlaylist("B CustomLevels");
  ASSERT_TRUE(p.has_value());
  EXPECT_THAT(p->items(scenario_manager_.get()),
              ElementsAre(EqualsProto(MakeItem("B S1 L2", 3)),
                          EqualsProto(MakeItem("B S1 L2.5", 3)),
                          EqualsProto(MakeItem("B S1 L3", 3))));

  // Huge range must be capped safely (<= 201 items).
  PlaylistDef huge;
  huge.mutable_levels()->set_base_scenario("B S1");
  huge.mutable_levels()->set_min_level(1);
  huge.mutable_levels()->set_max_level(10000);
  playlist_manager_->UpdatePlaylist("B HugeLevels", huge);
  auto huge_p = playlist_manager_->GetPlaylist("B HugeLevels");
  ASSERT_TRUE(huge_p.has_value());
  EXPECT_LE(huge_p->items(scenario_manager_.get()).size(), 201u);
}

TEST_F(PlaylistManagerTest, AutoCm360PlaylistRespectsSettingsManagerDefaults) {
  auto temp_dir = std::filesystem::temp_directory_path() /
                  ("gtest_playlist_mgr_" + std::to_string(GetNowEpochMicros()));
  ASSERT_TRUE(CreateDirectories(temp_dir));
  {
    auto settings_mgr = CreateSettingsManager(temp_dir / "settings.json",
                                              temp_dir / "themes",
                                              temp_dir / "textures",
                                              temp_dir / "crosshairs",
                                              nullptr,
                                              nullptr);
    ASSERT_TRUE(settings_mgr->Initialize().ok());
    settings_mgr->GetMutableCurrentSettings()->add_default_cm_per_360s(25);
    settings_mgr->GetMutableCurrentSettings()->add_default_cm_per_360s(50);
    playlist_manager_->RegisterDependencies(settings_mgr.get(), scenario_manager_.get());

    auto p = playlist_manager_->GetPlaylist("B S1 cm360");
    ASSERT_TRUE(p.has_value());
    EXPECT_THAT(
        p->items(scenario_manager_.get()),
        ElementsAre(EqualsProto(MakeItem("B S1 25cm")), EqualsProto(MakeItem("B S1 50cm"))));
    playlist_manager_->RegisterDependencies(nullptr, scenario_manager_.get());
  }
  std::error_code ec;
  std::filesystem::remove_all(temp_dir, ec);
}

TEST_F(PlaylistManagerTest, ReloadAndBundleExportSkipsDynamicSuffixPlaylists) {
  BundleFile bundle;
  auto* p1 = bundle.add_playlists();
  p1->set_name("Valid");
  *p1->mutable_def()->add_items() = MakeItem("B S1", 1);

  auto* p_dynamic = bundle.add_playlists();
  p_dynamic->set_name("Ignored 25cm");
  *p_dynamic->mutable_def()->add_items() = MakeItem("B S2", 1);

  playlist_manager_->UpdatePlaylist("B PreExisting", PlaylistDef{});
  auto old_run = playlist_manager_->GetRun("B PreExisting");
  ASSERT_NE(old_run, nullptr);

  playlist_manager_->StartReload();
  playlist_manager_->LoadPlaylistsFromBundle("B", bundle);
  playlist_manager_->FinishReload();

  EXPECT_THAT(*playlist_manager_->playlist_names(), ElementsAre("B Valid"));
  EXPECT_FALSE(playlist_manager_->GetPlaylist("B PreExisting").has_value());
  EXPECT_EQ(playlist_manager_->GetRun("B PreExisting"), nullptr);

  BundleFile exported;
  playlist_manager_->AddPlaylistsForBundle("B", &exported);
  ASSERT_EQ(exported.playlists_size(), 1);
  EXPECT_EQ(exported.playlists(0).name(), "Valid");
}

TEST_F(PlaylistManagerTest, RenameScenarioUpdatesDynamicCurrentPlaylistAndClearsActiveRuns) {
  scenario_manager_->UpdateScenario("B1 S1", MakeScenario(10));

  // Regular playlist sharing the same base name as the scenario must not be renamed.
  PlaylistDef regular;
  *regular.add_items() = MakeItem("B1 S1", 1);
  playlist_manager_->UpdatePlaylist("B1 S1", regular);

  // Active runs for dynamic Levels and cm360 playlists (including variations).
  auto levels_run = playlist_manager_->GetRun("B1 S1 Levels 25cm");
  ASSERT_NE(levels_run, nullptr);
  levels_run->IncrementRunDone("B1 S1 L1 25cm");

  auto cm360_run = playlist_manager_->GetRun("B1 S1 Poke cm360");
  ASSERT_NE(cm360_run, nullptr);
  cm360_run->IncrementRunDone("B1 S1 Poke 10cm");

  playlist_manager_->SetCurrentPlaylist("B1 S1 Levels 25cm");

  playlist_manager_->RenameScenarioInAllPlaylists("B1 S1", "B2 S1Renamed");

  EXPECT_EQ(playlist_manager_->current_playlist_name(), "B2 S1Renamed Levels 25cm");

  // Old dynamic runs were invalidated, so fresh runs are created with the renamed scenario.
  auto new_levels_run = playlist_manager_->GetCurrentRun();
  ASSERT_NE(new_levels_run, nullptr);
  EXPECT_NE(new_levels_run, levels_run);
  EXPECT_EQ(new_levels_run->playlist.name, "B2 S1Renamed Levels 25cm");
  EXPECT_EQ(new_levels_run->playlist.def().levels().base_scenario(), "B2 S1Renamed");
  ASSERT_FALSE(new_levels_run->progress_list.empty());
  EXPECT_EQ(new_levels_run->progress_list[0].item.scenario(), "B2 S1Renamed L1 25cm");
  EXPECT_EQ(new_levels_run->progress_list[0].runs_done, 0);

  auto new_cm360_run = playlist_manager_->GetRun("B2 S1Renamed Poke cm360");
  ASSERT_NE(new_cm360_run, nullptr);
  EXPECT_NE(new_cm360_run, cm360_run);
  EXPECT_EQ(new_cm360_run->playlist.name, "B2 S1Renamed Poke cm360");
  ASSERT_FALSE(new_cm360_run->progress_list.empty());
  EXPECT_EQ(new_cm360_run->progress_list[0].item.scenario(), "B2 S1Renamed Poke 10cm");
  EXPECT_EQ(new_cm360_run->progress_list[0].runs_done, 0);

  // Old cached run entries are gone (looking up old name creates a fresh run, not the old one).
  EXPECT_NE(playlist_manager_->GetRun("B1 S1 Levels 25cm"), levels_run);
  EXPECT_NE(playlist_manager_->GetRun("B1 S1 Poke cm360"), cm360_run);

  // Regular playlist with the same base name keeps its own name (while its item is updated).
  auto regular_playlist = playlist_manager_->GetPlaylist("B1 S1");
  ASSERT_TRUE(regular_playlist.has_value());
  EXPECT_EQ(regular_playlist->def().items(0).scenario(), "B2 S1Renamed");

  // If the current playlist is the regular playlist (not Levels/cm360), renaming a scenario
  // with the same base name must not rename current_playlist_name_.
  playlist_manager_->SetCurrentPlaylist("B1 S1 25cm");
  playlist_manager_->RenameScenarioInAllPlaylists("B1 S1", "B2 Other");
  EXPECT_EQ(playlist_manager_->current_playlist_name(), "B1 S1 25cm");
}
