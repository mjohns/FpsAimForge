#include "aim/core/playlist_manager.h"

#include <optional>

#include "aim/core/scenario_manager.h"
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
using ::testing::Property;
using ::testing::StrEq;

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
