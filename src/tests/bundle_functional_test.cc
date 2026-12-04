#include <filesystem>
#include <memory>
#include <random>
#include <string>

#include "aim/common/files.h"
#include "aim/common/log.h"
#include "aim/common/resource_name.h"
#include "aim/common/times.h"
#include "aim/core/bundle_manager.h"
#include "aim/core/file_system.h"
#include "aim/core/guide_manager.h"
#include "aim/core/playlist_manager.h"
#include "aim/core/scenario_manager.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "miniz.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

using namespace aim;
using ::protobuf_matchers::EqualsProto;
using ::testing::AllOf;
using ::testing::Contains;
using ::testing::ElementsAre;
using ::testing::Eq;
using ::testing::Field;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Optional;
using ::testing::Property;
using ::testing::StrEq;
using ::testing::UnorderedElementsAre;

namespace {

std::string MakeZip(const std::vector<std::pair<std::string, std::string>>& entries) {
  mz_zip_archive zip;
  memset(&zip, 0, sizeof(zip));
  EXPECT_TRUE(mz_zip_writer_init_heap(&zip, 0, 0));
  for (const auto& [name, data] : entries) {
    EXPECT_TRUE(
        mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), MZ_BEST_COMPRESSION));
  }
  void* buf = nullptr;
  size_t size = 0;
  EXPECT_TRUE(mz_zip_writer_finalize_heap_archive(&zip, &buf, &size));
  std::string zip_bytes(static_cast<const char*>(buf), size);
  mz_free(buf);
  mz_zip_writer_end(&zip);
  return zip_bytes;
}

auto EqualsScenario(const ScenarioItem& expected) {
  return AllOf(Field(&ScenarioItem::name, StrEq(expected.name)),
               Field(&ScenarioItem::unevaluated_def, EqualsProto(expected.unevaluated_def)));
}

auto EqualsResourceName(const ResourceName& expected) {
  return AllOf(Property(&ResourceName::bundle_name, StrEq(expected.bundle_name())),
               Property(&ResourceName::relative_name, StrEq(expected.relative_name())));
}

auto EqualsPlaylist(const Playlist& expected) {
  return AllOf(Property(&Playlist::def, EqualsProto(expected.def())),
               Field(&Playlist::name, StrEq(expected.name)));
}

BundleFile MakeBundleFile(const std::string& playlist_name) {
  BundleFile bundle;
  bundle.add_playlists()->set_name(playlist_name);
  return bundle;
}

BundlePackItem MakePackItem(const std::string& name, const std::string& playlist_name) {
  BundlePackItem item;
  item.set_name(name);
  *item.mutable_file() = MakeBundleFile(playlist_name);
  return item;
}

}  // namespace

class BundleFunctionalTest : public ::testing::Test {
 protected:
  std::filesystem::path temp_dir_path_;
  std::unique_ptr<FileSystem> fs_;
  std::unique_ptr<ScenarioManager> scenario_manager_;
  std::unique_ptr<PlaylistManager> playlist_manager_;
  std::unique_ptr<GuideManager> guide_manager_;
  std::unique_ptr<BundleManager> bundle_manager_;

  std::filesystem::path base_bundle_path_;
  std::filesystem::path user_bundle_path_;

  PlaylistDef PlaylistWithItems(const std::vector<std::string> scenario_names) {
    PlaylistDef def;
    for (const std::string& name : scenario_names) {
      auto* item = def.add_items();
      item->set_scenario(name);
      item->set_num_plays(1);
    }
    return def;
  }

  ScenarioDef DefaultScenarioDef() {
    ScenarioDef def;
    def.set_duration_seconds(60);
    def.mutable_overrides()->set_speed_multiplier(2);
    def.mutable_target_def()->add_profiles()->set_speed(1);
    return def;
  }

  std::vector<ScenarioItem> GetScenarios() {
    std::vector<ScenarioItem> result;
    for (const std::string& id : *scenario_manager_->scenario_names()) {
      auto scenario = scenario_manager_->GetScenario(id);
      EXPECT_TRUE(scenario.has_value()) << "Could not load scenario " << id;
      if (scenario) {
        result.push_back(*scenario);
      }
    }
    return result;
  }

  std::vector<Playlist> GetPlaylists() {
    std::vector<Playlist> result;
    for (const std::string& id : *playlist_manager_->playlist_names()) {
      auto playlist = playlist_manager_->GetPlaylist(id);
      EXPECT_TRUE(playlist.has_value()) << "Could not load playlist " << id;
      if (playlist) {
        result.push_back(*playlist);
      }
    }
    return result;
  }

  std::vector<GuideItem> GetGuides() {
    std::vector<GuideItem> result;
    for (const std::string& id : *guide_manager_->guide_names()) {
      auto guide = guide_manager_->GetGuide(id);
      EXPECT_TRUE(guide.has_value()) << "Could not load guide " << id;
      if (guide) {
        result.push_back(*guide);
      }
    }
    return result;
  }

  std::filesystem::path UserBundlePackPath(const std::string& pack_name) {
    return user_bundle_path_ / (pack_name + ".pack.bin");
  }

  std::filesystem::path UserBundlePath(const std::string& bundle_name) {
    return user_bundle_path_ / (bundle_name + ".bundle.json");
  }

  void SetUp() override {
    std::filesystem::path base_temp_path = std::filesystem::temp_directory_path();

    i64 timestamp = GetNowEpochMicros();

    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> distrib(1000, 9999);
    int random_suffix = distrib(gen);

    std::string unique_dir_name = "gtest_temp_bundle_functional_test_" + std::to_string(timestamp) +
                                  "_" + std::to_string(random_suffix);
    temp_dir_path_ = base_temp_path / unique_dir_name;

    ASSERT_TRUE(std::filesystem::create_directory(temp_dir_path_))
        << "Failed to create temporary directory: " << temp_dir_path_;

    auto base_path = temp_dir_path_ / "base";
    auto user_path = temp_dir_path_ / "user";
    fs_ = std::make_unique<FileSystem>(base_path, user_path);
    user_bundle_path_ = fs_->GetUserDataPath("bundles");
    base_bundle_path_ = fs_->GetBasePath("resources/bundles");

    std::filesystem::create_directory(base_path);
    std::filesystem::create_directory(user_path);

    scenario_manager_ = CreateScenarioManager();
    playlist_manager_ = CreatePlaylistManager();
    guide_manager_ = CreateGuideManager();
    bundle_manager_ = CreateBundleManager(
        fs_.get(), playlist_manager_.get(), scenario_manager_.get(), guide_manager_.get());

    playlist_manager_->RegisterDependencies(nullptr, scenario_manager_.get());
    scenario_manager_->RegisterRenameListener(
        std::bind_front(&PlaylistManager::RenameScenarioInAllPlaylists, playlist_manager_.get()));
    scenario_manager_->RegisterRenameListener(
        std::bind_front(&GuideManager::RenameScenarioInAllGuides, guide_manager_.get()));
    playlist_manager_->RegisterRenameListener(
        std::bind_front(&GuideManager::RenamePlaylistInAllGuides, guide_manager_.get()));

    CreateDirectories(user_bundle_path_);
    CreateDirectories(base_bundle_path_);
  }

  void TearDown() override {
    Logger::getInstance().logger()->flush();
    if (std::filesystem::exists(temp_dir_path_)) {
      ASSERT_TRUE(std::filesystem::remove_all(temp_dir_path_))
          << "Failed to remove temporary directory: " << temp_dir_path_;
    }
  }
};

TEST_F(BundleFunctionalTest, CreateScenario) {
  ResourceName scenario_name("Bundle", "Scenario");
  ScenarioDef def;
  def.set_duration_seconds(60);
  def.mutable_overrides()->set_speed_multiplier(2);
  def.mutable_target_def()->add_profiles()->set_speed(1);

  scenario_manager_->UpdateScenario(scenario_name.full_name(), def);

  ASSERT_THAT(*scenario_manager_->scenario_names(), ElementsAre("Bundle Scenario"));

  std::optional<ScenarioItem> original_scenario = scenario_manager_->GetScenario("Bundle Scenario");
  ASSERT_TRUE(original_scenario.has_value());
  EXPECT_THAT(original_scenario->unevaluated_def, EqualsProto(def));

  std::optional<ScenarioDef> evaluated =
      scenario_manager_->GetEvaluatedScenarioDef("Bundle Scenario");
  ASSERT_TRUE(evaluated.has_value());

  ScenarioDef expected_evaluated_def;
  expected_evaluated_def.set_duration_seconds(60);
  expected_evaluated_def.mutable_target_def()->add_profiles()->set_speed(2);
  EXPECT_THAT(*evaluated, EqualsProto(expected_evaluated_def));

  ScenarioDef expected_evaluated = def;
  expected_evaluated.mutable_target_def()->mutable_profiles(0)->set_speed(2);
  expected_evaluated.clear_overrides();

  auto scenarios = GetScenarios();
  ASSERT_EQ(scenarios.size(), 1);
  EXPECT_THAT(*original_scenario, EqualsScenario(scenarios[0]));

  // Make sure reloading from disk preserves the scenario
  EXPECT_THAT(bundle_manager_->GetDirtyBundles(), ElementsAre("Bundle"));
  bundle_manager_->SaveDirtyBundles();
  EXPECT_THAT(bundle_manager_->GetDirtyBundles(), IsEmpty());
  bundle_manager_->LoadBundlesFromDisk();

  auto reloaded_scenarios = GetScenarios();
  ASSERT_EQ(reloaded_scenarios.size(), 1);
  EXPECT_THAT(*original_scenario, EqualsScenario(reloaded_scenarios[0]));

  std::optional<ScenarioItem> reloaded_scenario = scenario_manager_->GetScenario("Bundle Scenario");
  ASSERT_TRUE(reloaded_scenario.has_value());
  EXPECT_THAT(*original_scenario, EqualsScenario(*reloaded_scenario));
}

TEST_F(BundleFunctionalTest, GetLevelScenario) {
  ResourceName scenario_name("Bundle", "Scenario");
  ScenarioDef def;
  def.mutable_overrides()->set_speed_multiplier(3);
  def.mutable_level_overrides()->set_speed_multiplier(2);
  def.mutable_target_def()->add_profiles()->set_speed(1);

  scenario_manager_->UpdateScenario(scenario_name.full_name(), def);

  std::optional<ScenarioItem> base_scenario =
      scenario_manager_->GetScenario(scenario_name.full_name());
  ASSERT_TRUE(base_scenario.has_value());
  EXPECT_THAT(base_scenario->unevaluated_def, EqualsProto(def));
  EXPECT_THAT(base_scenario->name, StrEq("Bundle Scenario"));

  std::optional<ScenarioItem> scenario_l1 = scenario_manager_->GetScenario("Bundle Scenario L1");
  ASSERT_TRUE(scenario_l1.has_value());
  EXPECT_THAT(scenario_l1->unevaluated_def, EqualsProto(def));
  EXPECT_THAT(scenario_l1->name, StrEq("Bundle Scenario L1"));

  std::optional<ScenarioItem> scenario_l1_with_cm =
      scenario_manager_->GetScenario("Bundle Scenario L1 25cm");
  ASSERT_TRUE(scenario_l1_with_cm.has_value());
  EXPECT_THAT(scenario_l1_with_cm->unevaluated_def, EqualsProto(def));
  EXPECT_THAT(scenario_l1_with_cm->name, StrEq("Bundle Scenario L1 25cm"));

  std::optional<ScenarioItem> scenario_neg_l1 =
      scenario_manager_->GetScenario("Bundle Scenario L-1");
  ASSERT_TRUE(scenario_neg_l1.has_value());
  EXPECT_THAT(scenario_neg_l1->unevaluated_def, EqualsProto(def));
  EXPECT_THAT(scenario_neg_l1->name, StrEq("Bundle Scenario L-1"));

  bundle_manager_->SaveDirtyBundles();
  bundle_manager_->LoadBundlesFromDisk();

  auto reloaded_scenarios = GetScenarios();
  ASSERT_EQ(reloaded_scenarios.size(), 1);
  EXPECT_THAT(*base_scenario, EqualsScenario(reloaded_scenarios[0]));
}

TEST_F(BundleFunctionalTest, GetEvaluatedLevelScenario) {
  auto create_evaluated_def = [](float speed) {
    ScenarioDef def;
    def.mutable_level_overrides()->set_speed_multiplier(2);
    def.mutable_target_def()->add_profiles()->set_speed(speed);
    return def;
  };

  ResourceName scenario_name("Bundle", "Scenario");
  ScenarioDef def;
  def.mutable_overrides()->set_speed_multiplier(3);
  def.mutable_level_overrides()->set_speed_multiplier(2);
  def.mutable_target_def()->add_profiles()->set_speed(1);

  scenario_manager_->UpdateScenario(scenario_name.full_name(), def);

  std::optional<ScenarioDef> scenario =
      scenario_manager_->GetEvaluatedScenarioDef(scenario_name.full_name());
  EXPECT_THAT(scenario, Optional(EqualsProto(create_evaluated_def(3))));

  scenario = scenario_manager_->GetEvaluatedScenarioDef("Bundle Scenario L0");
  EXPECT_THAT(scenario, Optional(EqualsProto(create_evaluated_def(3))));

  scenario = scenario_manager_->GetEvaluatedScenarioDef("Bundle Scenario L1");
  EXPECT_THAT(scenario, Optional(EqualsProto(create_evaluated_def(6))));

  scenario = scenario_manager_->GetEvaluatedScenarioDef("Bundle Scenario L-1");
  EXPECT_THAT(scenario, Optional(EqualsProto(create_evaluated_def(1.5))));

  scenario = scenario_manager_->GetEvaluatedScenarioDef("Bundle Scenario L2");
  EXPECT_THAT(scenario, Optional(EqualsProto(create_evaluated_def(12))));

  scenario = scenario_manager_->GetEvaluatedScenarioDef("Bundle Scenario L1 40s");
  ScenarioDef expected_duration_def = create_evaluated_def(6);
  expected_duration_def.set_duration_seconds(40);
  EXPECT_THAT(scenario, Optional(EqualsProto(expected_duration_def)));

  ScenarioDef ref;
  ref.mutable_overrides()->set_speed_multiplier(0.5);
  ref.mutable_level_overrides()->set_speed_multiplier(3);
  ref.mutable_reference_def()->set_scenario_name("Bundle Scenario L1");

  scenario_manager_->UpdateScenario("Bundle Ref", ref);

  auto create_evaluated_ref_def = [](float speed) {
    ScenarioDef def;
    def.mutable_level_overrides()->set_speed_multiplier(3);
    def.mutable_target_def()->add_profiles()->set_speed(speed);
    return def;
  };

  scenario = scenario_manager_->GetEvaluatedScenarioDef("Bundle Ref");
  EXPECT_THAT(scenario, Optional(EqualsProto(create_evaluated_ref_def(3))));

  scenario = scenario_manager_->GetEvaluatedScenarioDef("Bundle Ref L1");
  EXPECT_THAT(scenario, Optional(EqualsProto(create_evaluated_ref_def(9))));

  scenario = scenario_manager_->GetEvaluatedScenarioDef("Bundle Ref L-1");
  EXPECT_THAT(scenario, Optional(EqualsProto(create_evaluated_ref_def(1))));

  ScenarioItem scenario1 = *scenario_manager_->GetScenario("Bundle Ref");
  ScenarioItem scenario2 = *scenario_manager_->GetScenario("Bundle Scenario");

  bundle_manager_->SaveDirtyBundles();
  bundle_manager_->LoadBundlesFromDisk();

  auto reloaded_scenarios = GetScenarios();
  ASSERT_EQ(reloaded_scenarios.size(), 2);
  EXPECT_THAT(scenario1, EqualsScenario(reloaded_scenarios[0]));
  EXPECT_THAT(scenario2, EqualsScenario(reloaded_scenarios[1]));
}

TEST_F(BundleFunctionalTest, CreatePlaylist) {
  ResourceName playlist_name("Bundle", "Playlist");
  PlaylistDef def;
  def.add_items()->set_scenario("Bundle Scenario1");
  def.add_items()->set_scenario("Bundle Scenario2");

  playlist_manager_->UpdatePlaylist(playlist_name.full_name(), def);

  ASSERT_THAT(*playlist_manager_->playlist_names(), ElementsAre("Bundle Playlist"));

  std::optional<Playlist> original_playlist = playlist_manager_->GetPlaylist("Bundle Playlist");
  ASSERT_TRUE(original_playlist.has_value());
  EXPECT_THAT(original_playlist->def(), EqualsProto(def));

  // Make sure reloading from disk preserves the scenario
  EXPECT_THAT(bundle_manager_->GetDirtyBundles(), UnorderedElementsAre("Bundle"));
  bundle_manager_->SaveDirtyBundles();
  EXPECT_THAT(bundle_manager_->GetDirtyBundles(), IsEmpty());
  bundle_manager_->LoadBundlesFromDisk();

  auto reloaded_playlists = GetPlaylists();
  ASSERT_EQ(reloaded_playlists.size(), 1);
  EXPECT_THAT(*original_playlist, EqualsPlaylist(reloaded_playlists[0]));
}

TEST_F(BundleFunctionalTest, RenameScenarioInPlaylist) {
  ResourceName playlist_name("B1", "Playlist");

  scenario_manager_->UpdateScenario("B1 Scenario1", DefaultScenarioDef());
  scenario_manager_->UpdateScenario("B1 Scenario2", DefaultScenarioDef());
  scenario_manager_->UpdateScenario("B1 Scenario3", DefaultScenarioDef());
  scenario_manager_->UpdateScenario("B2 Scenario1", DefaultScenarioDef());
  scenario_manager_->UpdateScenario("B2 Scenario2", DefaultScenarioDef());
  scenario_manager_->UpdateScenario("B2 Scenario3", DefaultScenarioDef());

  playlist_manager_->UpdatePlaylist(
      "B1 Playlist",
      PlaylistWithItems({"B1 Scenario1", "B1 Scenario2", "B2 Scenario1", "B2 Scenario2"}));

  playlist_manager_->UpdatePlaylist(
      "B2 Playlist", PlaylistWithItems({"B1 Scenario1", "B1 Scenario2", "B2 Scenario2"}));

  playlist_manager_->AddScenarioToPlaylist("B1 Playlist", "B2 Scenario 1");

  auto playlist = playlist_manager_->GetPlaylist("B1 Playlist");
  ASSERT_TRUE(playlist.has_value());
  EXPECT_THAT(
      playlist->def(),
      EqualsProto(PlaylistWithItems(
          {"B1 Scenario1", "B1 Scenario2", "B2 Scenario1", "B2 Scenario2", "B2 Scenario 1"})));

  playlist = playlist_manager_->GetPlaylist("B2 Playlist");
  ASSERT_TRUE(playlist.has_value());
  EXPECT_THAT(playlist->def(),
              EqualsProto(PlaylistWithItems({"B1 Scenario1", "B1 Scenario2", "B2 Scenario2"})));

  // Make sure reloading from disk preserves the scenario
  EXPECT_THAT(bundle_manager_->GetDirtyBundles(), UnorderedElementsAre("B1", "B2"));
  bundle_manager_->SaveDirtyBundles();
  EXPECT_THAT(bundle_manager_->GetDirtyBundles(), IsEmpty());

  EXPECT_TRUE(scenario_manager_->RenameScenario("B1 Scenario1", "B3 Scenario3"));
  EXPECT_THAT(bundle_manager_->GetDirtyBundles(), UnorderedElementsAre("B1", "B2", "B3"));

  playlist = playlist_manager_->GetPlaylist("B1 Playlist");
  ASSERT_TRUE(playlist.has_value());
  EXPECT_THAT(
      playlist->def(),
      EqualsProto(PlaylistWithItems(
          {"B3 Scenario3", "B1 Scenario2", "B2 Scenario1", "B2 Scenario2", "B2 Scenario 1"})));

  playlist = playlist_manager_->GetPlaylist("B2 Playlist");
  ASSERT_TRUE(playlist.has_value());
  EXPECT_THAT(playlist->def(),
              EqualsProto(PlaylistWithItems({"B3 Scenario3", "B1 Scenario2", "B2 Scenario2"})));

  EXPECT_TRUE(bundle_manager_->SaveDirtyBundles());
  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());

  playlist = playlist_manager_->GetPlaylist("B1 Playlist");
  ASSERT_TRUE(playlist.has_value());
  EXPECT_THAT(
      playlist->def(),
      EqualsProto(PlaylistWithItems(
          {"B3 Scenario3", "B1 Scenario2", "B2 Scenario1", "B2 Scenario2", "B2 Scenario 1"})));
  EXPECT_TRUE(scenario_manager_->GetScenario("B3 Scenario3").has_value());
  EXPECT_FALSE(scenario_manager_->GetScenario("B1 Scenario1").has_value());
}

TEST_F(BundleFunctionalTest, LoadInitialBundles) {
  BundleFile af_bundle;
  af_bundle.add_playlists()->set_name("Playlist1");
  BundleFile user_bundle;
  user_bundle.add_playlists()->set_name("Playlist2");
  BundleFile other_bundle;
  other_bundle.add_playlists()->set_name("Playlist3");

  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("AF"), af_bundle));
  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("USER"), user_bundle));
  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("OTHER"), other_bundle));

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());

  BundleInfo af_info;
  af_info.set_bundle_name("AF");
  af_info.set_readonly(true);

  BundleInfo other_info;
  other_info.set_bundle_name("OTHER");
  other_info.set_readonly(true);

  BundleInfo user_info;
  user_info.set_bundle_name("USER");

  EXPECT_THAT(bundle_manager_->GetBundleNames(), ElementsAre("AF", "OTHER", "USER"));
  EXPECT_THAT(bundle_manager_->GetBundleInfos(),
              ElementsAre(EqualsProto(af_info), EqualsProto(other_info), EqualsProto(user_info)));

  // Make sure bundles.json recognizes a newly added bundle file.

  BundleFile new_bundle;
  new_bundle.add_playlists()->set_name("Playlist4");
  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("NEW"), new_bundle));

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());

  BundleInfo new_info;
  new_info.set_bundle_name("NEW");
  new_info.set_readonly(true);
  EXPECT_THAT(bundle_manager_->GetBundleInfos(),
              ElementsAre(EqualsProto(af_info),
                          EqualsProto(new_info),
                          EqualsProto(other_info),
                          EqualsProto(user_info)));

  // Reload bundles.json again and make sure it is set correctly.
  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());
  EXPECT_THAT(bundle_manager_->GetBundleInfos(),
              ElementsAre(EqualsProto(af_info),
                          EqualsProto(new_info),
                          EqualsProto(other_info),
                          EqualsProto(user_info)));

  EXPECT_THAT(bundle_manager_->GetBundleNames(), ElementsAre("AF", "NEW", "OTHER", "USER"));
}

TEST_F(BundleFunctionalTest, LoadInitialBundles_JustDefaultPack) {
  BundlePack default_pack;
  *default_pack.add_items() = MakePackItem("B1", "pack_bundle1");
  *default_pack.add_items() = MakePackItem("B2", "pack_bundle2");
  ASSERT_TRUE(WriteBinaryMessageToFile(UserBundlePackPath("Default"), default_pack));

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());

  BundleInfo info1;
  info1.set_bundle_name("B1");
  info1.set_readonly(true);

  BundleInfo info2;
  info2.set_bundle_name("B2");
  info2.set_readonly(true);

  EXPECT_THAT(bundle_manager_->GetBundleNames(), ElementsAre("B1", "B2"));
  EXPECT_THAT(bundle_manager_->GetWritableBundleNames(), ElementsAre("USER"));
  EXPECT_THAT(*playlist_manager_->playlist_names(),
              ElementsAre("B1 pack_bundle1", "B2 pack_bundle2"));

  EXPECT_THAT(bundle_manager_->GetBundleInfos(),
              ElementsAre(EqualsProto(info1), EqualsProto(info2)));

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());
  EXPECT_THAT(*playlist_manager_->playlist_names(),
              ElementsAre("B1 pack_bundle1", "B2 pack_bundle2"));
}

TEST_F(BundleFunctionalTest, LoadInitialBundles_BundleOverridesFromPack) {
  BundlePack default_pack;
  *default_pack.add_items() = MakePackItem("B1", "pack_bundle1");
  *default_pack.add_items() = MakePackItem("B2", "pack_bundle2");
  *default_pack.add_items() = MakePackItem("B3", "pack_bundle3");
  ASSERT_TRUE(WriteBinaryMessageToFile(UserBundlePackPath("Default"), default_pack));

  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("AF"), MakeBundleFile("af_bundle")));
  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("B1"), MakeBundleFile("explicit_bundle1")));

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());

  BundleInfo info1;
  info1.set_bundle_name("B1");
  info1.set_readonly(true);

  BundleInfo info2;
  info2.set_bundle_name("B2");
  info2.set_readonly(true);

  BundleInfo info3;
  info3.set_bundle_name("B3");
  info3.set_readonly(true);

  BundleInfo af_info;
  af_info.set_bundle_name("AF");
  af_info.set_readonly(true);

  EXPECT_THAT(bundle_manager_->GetBundleNames(), ElementsAre("AF", "B1", "B2", "B3"));
  EXPECT_THAT(bundle_manager_->GetWritableBundleNames(), ElementsAre("USER"));
  EXPECT_THAT(
      *playlist_manager_->playlist_names(),
      ElementsAre("AF af_bundle", "B1 explicit_bundle1", "B2 pack_bundle2", "B3 pack_bundle3"));

  EXPECT_THAT(
      bundle_manager_->GetBundleInfos(),
      ElementsAre(
          EqualsProto(af_info), EqualsProto(info1), EqualsProto(info2), EqualsProto(info3)));
}

TEST_F(BundleFunctionalTest, TestUpdateBundleInfo) {
  BundleFile af_bundle;
  af_bundle.add_playlists()->set_name("Playlist1");
  BundleFile user_bundle;
  user_bundle.add_playlists()->set_name("Playlist2");

  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("AF"), af_bundle));
  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("USER"), user_bundle));

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());

  BundleInfo af_info;
  af_info.set_bundle_name("AF");
  af_info.set_readonly(true);

  BundleInfo user_info;
  user_info.set_bundle_name("USER");

  EXPECT_THAT(bundle_manager_->GetBundleInfos(),
              ElementsAre(EqualsProto(af_info), EqualsProto(user_info)));

  af_info.set_readonly(false);
  bundle_manager_->UpdateBundleInfo(af_info);

  EXPECT_THAT(bundle_manager_->GetBundleInfos(),
              ElementsAre(EqualsProto(af_info), EqualsProto(user_info)));

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());
  EXPECT_THAT(bundle_manager_->GetBundleInfos(),
              ElementsAre(EqualsProto(af_info), EqualsProto(user_info)));

  // Can't make USER readonly.
  user_info.set_readonly(true);
  bundle_manager_->UpdateBundleInfo(user_info);

  user_info.clear_readonly();
  EXPECT_THAT(bundle_manager_->GetBundleInfo("USER"), Optional(EqualsProto(user_info)));
}

TEST_F(BundleFunctionalTest, TestDeleteBundle) {
  BundleFile af_bundle;
  af_bundle.add_playlists()->set_name("Playlist1");
  BundleFile user_bundle;
  user_bundle.add_playlists()->set_name("Playlist2");

  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("AF"), af_bundle));
  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("USER"), user_bundle));

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());

  BundleInfo af_info;
  af_info.set_bundle_name("AF");
  af_info.set_readonly(true);

  BundleInfo user_info;
  user_info.set_bundle_name("USER");

  EXPECT_THAT(bundle_manager_->GetBundleInfos(),
              ElementsAre(EqualsProto(af_info), EqualsProto(user_info)));

  bundle_manager_->DeleteBundle("USER");

  EXPECT_THAT(bundle_manager_->GetBundleInfos(), ElementsAre(EqualsProto(af_info)));

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());
  EXPECT_THAT(bundle_manager_->GetBundleInfos(), ElementsAre(EqualsProto(af_info)));
}

TEST_F(BundleFunctionalTest, TestZipToBundlePack) {
  std::filesystem::path test_data_dir = TEST_DATA_DIR;
  std::optional<std::string> zip_content =
      ReadFileContentAsString(test_data_dir / "github_bundles.zip");
  ASSERT_TRUE(zip_content.has_value());

  std::shared_ptr<BundlePack> maybe_pack = ConvertZipToBundlePack(*zip_content);
  ASSERT_TRUE(maybe_pack != nullptr);

  const BundlePack& pack = *maybe_pack;
  ASSERT_THAT(pack.items_size(), Eq(5));
  for (const auto& item : pack.items()) {
    EXPECT_TRUE(IsValidBundleName(item.name()));
    EXPECT_NE(item.name(), kUserBundleName);
    bool has_content = item.file().scenarios_size() > 0 || item.file().playlists_size() > 0 ||
                       item.file().guides_size() > 0;
    EXPECT_TRUE(has_content) << "Bundle " << item.name() << " was unexpectedly empty";
  }
}

TEST_F(BundleFunctionalTest, GetGithubRepoNameFromUrl) {
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com/mjohns/FpsAimForgeBundles"),
              StrEq("mjohns/FpsAimForgeBundles"));
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com/mjohns/FpsAimForgeBundles.git"),
              StrEq("mjohns/FpsAimForgeBundles"));
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com/mjohns/FpsAimForgeBundles/"),
              StrEq("mjohns/FpsAimForgeBundles"));
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com/my-org/my_repo.v2"),
              StrEq("my-org/my_repo.v2"));
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://foo.com/mjohns/FpsAimForgeBundles"), StrEq(""));

  // Reject path injection, extra segments, traversal, queries, fragments, and malformed repos.
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com/mjohns"), StrEq(""));
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com/mjohns/"), StrEq(""));
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com//repo"), StrEq(""));
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com/owner/repo/extra"), StrEq(""));
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com/owner/.."), StrEq(""));
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com/../owner"), StrEq(""));
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com/owner/repo?branch=evil"), StrEq(""));
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com/owner/repo#frag"), StrEq(""));
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com/owner/repo%2f.."), StrEq(""));
  EXPECT_THAT(GetGithubRepoNameFromUrl("https://github.com/owner/repo "), StrEq(""));
}

TEST_F(BundleFunctionalTest, RejectsPathTraversalInBundlesAndPacks) {
  auto outside_bundle = temp_dir_path_ / "user" / "outside.bundle.json";
  auto outside_pack = temp_dir_path_ / "user" / "outside.pack.bin";
  ASSERT_TRUE(WriteStringToFile(outside_bundle, "keep_bundle"));
  ASSERT_TRUE(WriteStringToFile(outside_pack, "keep_pack"));

  // Save/Copy/Delete bundle with traversal names must be rejected.
  EXPECT_FALSE(bundle_manager_->SaveBundle("../outside"));
  EXPECT_FALSE(bundle_manager_->CopyBundle("USER", "../outside"));
  EXPECT_FALSE(bundle_manager_->CopyBundle("../outside", "SAFE"));
  bundle_manager_->DeleteBundle("../outside");

  // Update/Delete bundle pack with traversal names must be rejected.
  BundlePackInfo evil_pack;
  evil_pack.set_bundle_pack_name("../outside");
  bundle_manager_->UpdateBundlePackInfo(evil_pack);
  EXPECT_FALSE(bundle_manager_->GetBundlePackInfo("../outside").has_value());
  bundle_manager_->DeleteBundlePack("../outside");

  // Outside files must still exist with original content.
  EXPECT_THAT(ReadFileContentAsString(outside_bundle),
              Optional(::testing::StartsWith("keep_bundle")));
  EXPECT_THAT(ReadFileContentAsString(outside_pack), Optional(::testing::StartsWith("keep_pack")));

  // Pack containing invalid/traversal bundle names must skip them on load.
  BundlePack crafted_pack;
  *crafted_pack.add_items() = MakePackItem("../evil", "evil_playlist");
  *crafted_pack.add_items() = MakePackItem("GOOD", "good_playlist");
  ASSERT_TRUE(WriteBinaryMessageToFile(UserBundlePackPath("Default"), crafted_pack));

  bundle_manager_->LoadBundlesFromDisk();
  EXPECT_THAT(bundle_manager_->GetBundleNames(), ElementsAre("GOOD"));
  EXPECT_FALSE(bundle_manager_->GetBundleInfo("../evil").has_value());
}

TEST_F(BundleFunctionalTest, ConvertZipToBundlePackRejectsZipBombsAndExcessEntries) {
  // 1. Archive with more entries than kMaxBundlePackZipEntries must be rejected.
  {
    std::vector<std::pair<std::string, std::string>> entries;
    entries.reserve(kMaxBundlePackZipEntries + 1);
    for (uint32_t i = 0; i <= kMaxBundlePackZipEntries; ++i) {
      entries.emplace_back(std::format("file_{}.txt", i), "x");
    }
    std::string too_many_entries_zip = MakeZip(entries);
    EXPECT_EQ(ConvertZipToBundlePack(too_many_entries_zip), nullptr);
  }

  // 2. Single entry exceeding kMaxBundlePackZipEntryBytes (zip bomb) must be rejected.
  {
    std::string huge_zeros(kMaxBundlePackZipEntryBytes + 1024, ' ');
    std::string zip_bomb = MakeZip({{"BOMB.bundle.json", huge_zeros}});
    // Verify high compression ratio (compressed zip is tiny compared to decompressed size).
    ASSERT_LT(zip_bomb.size(), 1024u * 1024u);
    EXPECT_EQ(ConvertZipToBundlePack(zip_bomb), nullptr);
  }

  // 3. Invalid bundle names (and USER) in a valid zip must be skipped while valid ones load.
  {
    std::string valid_json = MessageToJson(MakeBundleFile("p1"));
    std::string mixed_zip = MakeZip({
        {"repo/USER.bundle.json", valid_json},
        {"repo/bad-name.bundle.json", valid_json},
        {"repo\\GOOD.bundle.json", valid_json},
    });
    auto pack = ConvertZipToBundlePack(mixed_zip);
    ASSERT_NE(pack, nullptr);
    ASSERT_EQ(pack->items_size(), 1);
    EXPECT_EQ(pack->items(0).name(), "GOOD");
  }
}

TEST_F(BundleFunctionalTest, GetLoadedBundleDetailsDoesNotMutateMapOrInvalidateReferences) {
  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("AF"), MakeBundleFile("af_bundle")));
  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());

  const LoadedBundleDetails& af_details = bundle_manager_->GetLoadedBundleDetails("AF");
  EXPECT_TRUE(af_details.loaded_from_file);

  // Querying many unknown bundle names must return the same empty object and must not mutate the
  // underlying map or trigger a rehash that invalidates |af_details|.
  const LoadedBundleDetails& first_missing = bundle_manager_->GetLoadedBundleDetails("MISSING_0");
  EXPECT_FALSE(first_missing.loaded_from_file);
  EXPECT_TRUE(first_missing.bundle_packs.empty());
  EXPECT_TRUE(first_missing.loaded_from_bundle_pack.empty());

  for (int i = 1; i < 200; ++i) {
    const LoadedBundleDetails& missing =
        bundle_manager_->GetLoadedBundleDetails(std::format("MISSING_{}", i));
    EXPECT_EQ(&missing, &first_missing);
  }

  EXPECT_EQ(&bundle_manager_->GetLoadedBundleDetails("AF"), &af_details);
  EXPECT_TRUE(af_details.loaded_from_file);
}

TEST_F(BundleFunctionalTest, ValidAndInvalidBundleAndPackNames) {
  EXPECT_TRUE(IsValidBundleName("AF"));
  EXPECT_TRUE(IsValidBundleName("My_Bundle_123"));
  EXPECT_FALSE(IsValidBundleName(""));
  EXPECT_FALSE(IsValidBundleName("Has Space"));
  EXPECT_FALSE(IsValidBundleName("has-dash"));
  EXPECT_FALSE(IsValidBundleName("has.dot"));
  EXPECT_FALSE(IsValidBundleName("../escape"));
  EXPECT_FALSE(IsValidBundleName("CON"));

  EXPECT_TRUE(IsValidBundlePackName("Default"));
  EXPECT_TRUE(IsValidBundlePackName("My Pack v1.2-beta"));
  EXPECT_FALSE(IsValidBundlePackName(""));
  EXPECT_FALSE(IsValidBundlePackName(".."));
  EXPECT_FALSE(IsValidBundlePackName("sub/pack"));
  EXPECT_FALSE(IsValidBundlePackName("../escape"));
  EXPECT_FALSE(IsValidBundlePackName("NUL"));
}

TEST_F(BundleFunctionalTest, CreateAndReloadGuideAndRenamePlaylistInGuide) {
  playlist_manager_->UpdatePlaylist("B1 P1", PlaylistWithItems({"B1 S1"}));

  GuideDef guide_def;
  auto* section = guide_def.add_sections();
  section->set_text("Intro");
  section->add_playlists("B1 P1");
  section->add_playlists("B1 P1 25cm");
  section->add_guides("B1 SubGuide");

  guide_manager_->UpdateGuide("B1 MainGuide", guide_def);
  EXPECT_THAT(bundle_manager_->GetDirtyBundles(), UnorderedElementsAre("B1"));
  EXPECT_TRUE(bundle_manager_->SaveDirtyBundles());
  EXPECT_THAT(bundle_manager_->GetDirtyBundles(), IsEmpty());

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());
  auto loaded_guides = GetGuides();
  ASSERT_EQ(loaded_guides.size(), 1);
  EXPECT_EQ(loaded_guides[0].name, "B1 MainGuide");
  EXPECT_THAT(loaded_guides[0].def, EqualsProto(guide_def));

  // Renaming the playlist should update the guide via the rename listener and dirty both bundles.
  EXPECT_TRUE(playlist_manager_->RenamePlaylist("B1 P1", "B2 P2"));
  EXPECT_THAT(bundle_manager_->GetDirtyBundles(), UnorderedElementsAre("B1", "B2"));
  EXPECT_TRUE(bundle_manager_->SaveDirtyBundles());
  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());

  auto updated_guide = guide_manager_->GetGuide("B1 MainGuide");
  ASSERT_TRUE(updated_guide.has_value());
  GuideDef expected_guide;
  auto* expected_section = expected_guide.add_sections();
  expected_section->set_text("Intro");
  expected_section->add_playlists("B2 P2");
  expected_section->add_playlists("B2 P2 25cm");
  expected_section->add_guides("B1 SubGuide");
  EXPECT_THAT(updated_guide->def, EqualsProto(expected_guide));
}

TEST_F(BundleFunctionalTest, CopyBundleRewritesInternalReferencesAndPreservesExternal) {
  // Populate source bundle SRC and external bundle EXT.
  scenario_manager_->UpdateScenario("EXT Base", DefaultScenarioDef());
  scenario_manager_->UpdateScenario("SRC Base", DefaultScenarioDef());

  ScenarioDef ref_internal;
  ref_internal.mutable_reference_def()->set_scenario_name("SRC Base L2");
  scenario_manager_->UpdateScenario("SRC RefInternal", ref_internal);

  ScenarioDef ref_external;
  ref_external.mutable_reference_def()->set_scenario_name("EXT Base 30cm");
  scenario_manager_->UpdateScenario("SRC RefExternal", ref_external);

  playlist_manager_->UpdatePlaylist(
      "SRC ItemsPlaylist", PlaylistWithItems({"SRC Base", "SRC RefInternal 25cm", "EXT Base"}));

  PlaylistDef levels_playlist;
  levels_playlist.mutable_levels()->set_base_scenario("SRC Base 40s");
  levels_playlist.mutable_levels()->set_max_level(3);
  playlist_manager_->UpdatePlaylist("SRC LevelsPlaylist", levels_playlist);

  PlaylistDef external_levels;
  external_levels.mutable_levels()->set_base_scenario("EXT Base");
  external_levels.mutable_levels()->set_max_level(2);
  playlist_manager_->UpdatePlaylist("SRC ExtLevelsPlaylist", external_levels);

  GuideDef guide;
  auto* sec = guide.add_sections();
  sec->add_playlists("SRC ItemsPlaylist");
  sec->add_playlists("SRC LevelsPlaylist 25cm");
  sec->add_playlists("EXT OtherPlaylist");
  sec->add_guides("SRC SubGuide");
  sec->add_guides("EXT OtherGuide");
  guide_manager_->UpdateGuide("SRC Guide", guide);

  EXPECT_TRUE(bundle_manager_->SaveDirtyBundles());
  ASSERT_TRUE(bundle_manager_->CopyBundle("SRC", "DST"));

  // Copied bundle should be loaded immediately from disk.
  EXPECT_TRUE(scenario_manager_->GetScenario("DST Base").has_value());

  auto dst_ref_internal = scenario_manager_->GetScenario("DST RefInternal");
  ASSERT_TRUE(dst_ref_internal.has_value());
  EXPECT_EQ(dst_ref_internal->unevaluated_def.reference_def().scenario_name(), "DST Base L2");

  auto dst_ref_external = scenario_manager_->GetScenario("DST RefExternal");
  ASSERT_TRUE(dst_ref_external.has_value());
  EXPECT_EQ(dst_ref_external->unevaluated_def.reference_def().scenario_name(), "EXT Base 30cm");

  auto dst_items_playlist = playlist_manager_->GetPlaylist("DST ItemsPlaylist");
  ASSERT_TRUE(dst_items_playlist.has_value());
  EXPECT_THAT(dst_items_playlist->def(),
              EqualsProto(PlaylistWithItems({"DST Base", "DST RefInternal 25cm", "EXT Base"})));

  auto dst_levels_playlist = playlist_manager_->GetPlaylist("DST LevelsPlaylist");
  ASSERT_TRUE(dst_levels_playlist.has_value());
  EXPECT_EQ(dst_levels_playlist->def().levels().base_scenario(), "DST Base 40s");

  auto dst_ext_levels = playlist_manager_->GetPlaylist("DST ExtLevelsPlaylist");
  ASSERT_TRUE(dst_ext_levels.has_value());
  EXPECT_EQ(dst_ext_levels->def().levels().base_scenario(), "EXT Base");

  auto dst_guide = guide_manager_->GetGuide("DST Guide");
  ASSERT_TRUE(dst_guide.has_value());
  ASSERT_EQ(dst_guide->def.sections_size(), 1);
  EXPECT_THAT(dst_guide->def.sections(0).playlists(),
              ElementsAre("DST ItemsPlaylist", "DST LevelsPlaylist 25cm", "EXT OtherPlaylist"));
  EXPECT_THAT(dst_guide->def.sections(0).guides(), ElementsAre("DST SubGuide", "EXT OtherGuide"));
}

TEST_F(BundleFunctionalTest, SaveBundleAndSaveDirtyBundlesRespectReadonly) {
  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("RO"), MakeBundleFile("orig_ro")));
  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("USER"), MakeBundleFile("orig_user")));
  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());

  EXPECT_TRUE(bundle_manager_->IsBundleReadonly("RO"));
  EXPECT_FALSE(bundle_manager_->IsBundleReadonly("USER"));
  EXPECT_FALSE(bundle_manager_->IsBundleReadonly("UNKNOWN"));

  // Attempting to save a readonly bundle directly must fail and preserve disk content.
  playlist_manager_->UpdatePlaylist("RO modified", PlaylistWithItems({"RO S1"}));
  EXPECT_FALSE(bundle_manager_->SaveBundle("RO"));

  // SaveDirtyBundles returns false if any dirty bundle is readonly, while still saving writable
  // dirty bundles and clearing the dirty set.
  playlist_manager_->UpdatePlaylist("USER new_playlist", PlaylistWithItems({"USER S1"}));
  EXPECT_THAT(bundle_manager_->GetDirtyBundles(), UnorderedElementsAre("RO", "USER"));
  EXPECT_FALSE(bundle_manager_->SaveDirtyBundles());
  EXPECT_THAT(bundle_manager_->GetDirtyBundles(), IsEmpty());

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());
  EXPECT_TRUE(playlist_manager_->GetPlaylist("RO orig_ro").has_value());
  EXPECT_FALSE(playlist_manager_->GetPlaylist("RO modified").has_value());
  EXPECT_TRUE(playlist_manager_->GetPlaylist("USER new_playlist").has_value());
}

TEST_F(BundleFunctionalTest, ArchivedBundlesAndDefaultWritableFallback) {
  // With no bundles loaded, GetBundleNames / GetWritableBundleNames fall back to USER.
  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());
  EXPECT_THAT(bundle_manager_->GetBundleNames(), ElementsAre("USER"));
  EXPECT_THAT(bundle_manager_->GetWritableBundleNames(), ElementsAre("USER"));
  EXPECT_EQ(bundle_manager_->GetDefaultWritableBundleName(), "USER");

  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("B1"), MakeBundleFile("p1")));
  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("B2"), MakeBundleFile("p2")));
  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());

  // Make B2 writable and archive B1.
  BundleInfo b1_info;
  b1_info.set_bundle_name("B1");
  b1_info.set_readonly(true);
  b1_info.set_archived(true);
  bundle_manager_->UpdateBundleInfo(b1_info);

  BundleInfo b2_info;
  b2_info.set_bundle_name("B2");
  b2_info.set_readonly(false);
  bundle_manager_->UpdateBundleInfo(b2_info);

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());
  EXPECT_THAT(bundle_manager_->GetBundleNames(), ElementsAre("B2"));
  EXPECT_THAT(bundle_manager_->GetWritableBundleNames(), ElementsAre("B2"));
  EXPECT_EQ(bundle_manager_->GetDefaultWritableBundleName(), "B2");
  EXPECT_FALSE(playlist_manager_->GetPlaylist("B1 p1").has_value());
  EXPECT_TRUE(playlist_manager_->GetPlaylist("B2 p2").has_value());

  // Archiving B2 as well leaves no active bundles -> fallback to USER.
  b2_info.set_archived(true);
  bundle_manager_->UpdateBundleInfo(b2_info);
  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());
  EXPECT_THAT(bundle_manager_->GetBundleNames(), ElementsAre("USER"));
  EXPECT_THAT(bundle_manager_->GetWritableBundleNames(), ElementsAre("USER"));
  EXPECT_EQ(bundle_manager_->GetDefaultWritableBundleName(), "USER");
  EXPECT_THAT(*playlist_manager_->playlist_names(), IsEmpty());
  EXPECT_EQ(bundle_manager_->GetBundleInfos().size(), 2u);
}

TEST_F(BundleFunctionalTest, MultipleBundlePacksPinningArchivingAndLoadedDetails) {
  BundlePack pack_a;
  *pack_a.add_items() = MakePackItem("SHARED", "from_pack_a");
  *pack_a.add_items() = MakePackItem("ONLY_A", "only_a_playlist");
  ASSERT_TRUE(WriteBinaryMessageToFile(UserBundlePackPath("PackA"), pack_a));

  BundlePack pack_b;
  *pack_b.add_items() = MakePackItem("SHARED", "from_pack_b");
  *pack_b.add_items() = MakePackItem("ONLY_B", "only_b_playlist");
  ASSERT_TRUE(WriteBinaryMessageToFile(UserBundlePackPath("PackB"), pack_b));

  BundlePack default_pack;
  *default_pack.add_items() = MakePackItem("DEF", "default_playlist");
  ASSERT_TRUE(WriteBinaryMessageToFile(UserBundlePackPath("Default"), default_pack));

  // Pin SHARED to PackA via BundleInfo.
  BundleInfo shared_info;
  shared_info.set_bundle_name("SHARED");
  shared_info.set_readonly(true);
  shared_info.set_bundle_pack_name("PackA");
  bundle_manager_->UpdateBundleInfo(shared_info);

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());

  // Default pack metadata should be auto-initialized and list its bundle names.
  auto default_pack_info = bundle_manager_->GetBundlePackInfo("Default");
  ASSERT_TRUE(default_pack_info.has_value());
  EXPECT_TRUE(default_pack_info->automatically_check_for_updates());
  EXPECT_FALSE(default_pack_info->source_url().empty());
  EXPECT_THAT(default_pack_info->bundle_names(), ElementsAre("DEF"));

  // SHARED must load from PackA and report both PackA and PackB in LoadedBundleDetails.
  EXPECT_TRUE(playlist_manager_->GetPlaylist("SHARED from_pack_a").has_value());
  EXPECT_FALSE(playlist_manager_->GetPlaylist("SHARED from_pack_b").has_value());
  const LoadedBundleDetails& shared_details = bundle_manager_->GetLoadedBundleDetails("SHARED");
  EXPECT_FALSE(shared_details.loaded_from_file);
  EXPECT_EQ(shared_details.loaded_from_bundle_pack, "PackA");
  EXPECT_THAT(shared_details.bundle_packs, UnorderedElementsAre("PackA", "PackB"));

  // Re-pin SHARED to PackB.
  shared_info.set_bundle_pack_name("PackB");
  bundle_manager_->UpdateBundleInfo(shared_info);
  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());
  EXPECT_TRUE(playlist_manager_->GetPlaylist("SHARED from_pack_b").has_value());
  EXPECT_EQ(bundle_manager_->GetLoadedBundleDetails("SHARED").loaded_from_bundle_pack, "PackB");

  // Override SHARED with an individual file on disk.
  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("SHARED"), MakeBundleFile("from_file")));
  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());
  EXPECT_TRUE(playlist_manager_->GetPlaylist("SHARED from_file").has_value());
  EXPECT_TRUE(bundle_manager_->GetLoadedBundleDetails("SHARED").loaded_from_file);

  // Archive PackB: ONLY_B should no longer load.
  BundlePackInfo pack_b_info;
  pack_b_info.set_bundle_pack_name("PackB");
  pack_b_info.set_archived(true);
  bundle_manager_->UpdateBundlePackInfo(pack_b_info);
  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());
  EXPECT_FALSE(playlist_manager_->GetPlaylist("ONLY_B only_b_playlist").has_value());
  EXPECT_TRUE(playlist_manager_->GetPlaylist("ONLY_A only_a_playlist").has_value());
}

TEST_F(BundleFunctionalTest, UpdateRenameAndDeleteBundlePack) {
  BundlePack custom_pack;
  *custom_pack.add_items() = MakePackItem("CUSTOM", "custom_playlist");
  ASSERT_TRUE(WriteBinaryMessageToFile(UserBundlePackPath("CustomPack"), custom_pack));

  BundlePackInfo pack_info;
  pack_info.set_bundle_pack_name("CustomPack");
  pack_info.set_source_url("https://github.com/owner/repo");
  bundle_manager_->UpdateBundlePackInfo(pack_info);

  EXPECT_THAT(bundle_manager_->LoadBundlesFromDisk(), IsEmpty());
  EXPECT_THAT(bundle_manager_->GetBundlePackNames(), ElementsAre("CustomPack", "Default"));
  auto loaded_info = bundle_manager_->GetBundlePackInfo("CustomPack");
  ASSERT_TRUE(loaded_info.has_value());
  EXPECT_EQ(loaded_info->source_url(), "https://github.com/owner/repo");
  EXPECT_THAT(loaded_info->bundle_names(), ElementsAre("CUSTOM"));
  EXPECT_TRUE(playlist_manager_->GetPlaylist("CUSTOM custom_playlist").has_value());

  // Rename metadata entry using remove_old_pack_name.
  BundlePackInfo renamed_info = *loaded_info;
  renamed_info.set_bundle_pack_name("RenamedPack");
  bundle_manager_->UpdateBundlePackInfo(renamed_info, "CustomPack");
  EXPECT_FALSE(bundle_manager_->GetBundlePackInfo("CustomPack").has_value());
  EXPECT_TRUE(bundle_manager_->GetBundlePackInfo("RenamedPack").has_value());
  EXPECT_THAT(bundle_manager_->GetBundlePackNames(), ElementsAre("Default", "RenamedPack"));

  // Delete pack file and metadata; pack-only bundle should disappear after reload.
  ASSERT_TRUE(WriteBinaryMessageToFile(UserBundlePackPath("RenamedPack"), custom_pack));
  bundle_manager_->DeleteBundlePack("CustomPack");
  bundle_manager_->DeleteBundlePack("RenamedPack");
  EXPECT_FALSE(std::filesystem::exists(UserBundlePackPath("CustomPack")));
  EXPECT_FALSE(std::filesystem::exists(UserBundlePackPath("RenamedPack")));
  EXPECT_FALSE(bundle_manager_->GetBundlePackInfo("RenamedPack").has_value());
  EXPECT_FALSE(playlist_manager_->GetPlaylist("CUSTOM custom_playlist").has_value());
}

TEST_F(BundleFunctionalTest, LoadBundlesFromDiskReportsErrorsForCorruptAndInvalidFiles) {
  // 1. Corrupt bundles.json.
  ASSERT_TRUE(WriteStringToFile(user_bundle_path_ / "bundles.json", "{not valid json"));
  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("GOOD"), MakeBundleFile("good_playlist")));
  auto errors = bundle_manager_->LoadBundlesFromDisk();
  EXPECT_THAT(errors, Contains(HasSubstr("bundles.json")));
  EXPECT_TRUE(playlist_manager_->GetPlaylist("GOOD good_playlist").has_value());

  // 2. bundles.json with invalid bundle name, invalid pack name, and USER marked readonly.
  BundleInfoFile info_file;
  auto* invalid_bundle_info = info_file.add_bundles();
  invalid_bundle_info->set_bundle_name("bad-name");
  auto* readonly_user_info = info_file.add_bundles();
  readonly_user_info->set_bundle_name("USER");
  readonly_user_info->set_readonly(true);
  auto* invalid_pack_info = info_file.add_bundle_packs();
  invalid_pack_info->set_bundle_pack_name("../bad_pack");
  ASSERT_TRUE(WriteJsonMessageToFile(user_bundle_path_ / "bundles.json", info_file));

  // 3. Invalid bundle filename, unparseable bundle json, and unparseable pack binary.
  ASSERT_TRUE(WriteJsonMessageToFile(UserBundlePath("bad-file"), MakeBundleFile("ignored")));
  ASSERT_TRUE(WriteStringToFile(UserBundlePath("CORRUPT"), "{invalid json"));
  ASSERT_TRUE(WriteStringToFile(UserBundlePackPath("CorruptPack"), "not a valid protobuf!!!"));

  errors = bundle_manager_->LoadBundlesFromDisk();
  EXPECT_THAT(errors, Contains(HasSubstr("bad-name")));
  EXPECT_THAT(errors, Contains(HasSubstr("../bad_pack")));
  EXPECT_THAT(errors, Contains(HasSubstr("bad-file")));
  EXPECT_THAT(errors, Contains(HasSubstr("CORRUPT")));
  EXPECT_THAT(errors, Contains(HasSubstr("CorruptPack")));

  // USER readonly must have been cleared on load, and GOOD must still be loaded.
  EXPECT_FALSE(bundle_manager_->IsBundleReadonly("USER"));
  auto user_info = bundle_manager_->GetBundleInfo("USER");
  ASSERT_TRUE(user_info.has_value());
  EXPECT_FALSE(user_info->readonly());
  EXPECT_TRUE(playlist_manager_->GetPlaylist("GOOD good_playlist").has_value());
}

TEST_F(BundleFunctionalTest, ConvertZipToBundlePackEdgeCases) {
  // 1. Non-zip / empty content returns nullptr.
  EXPECT_EQ(ConvertZipToBundlePack(""), nullptr);
  EXPECT_EQ(ConvertZipToBundlePack("not a zip archive"), nullptr);

  // 2. Non-.bundle.json files, directories, duplicates, and malformed JSON entries.
  std::string good1 = MessageToJson(MakeBundleFile("first_version"));
  std::string good2 = MessageToJson(MakeBundleFile("second_version"));
  std::string another = MessageToJson(MakeBundleFile("other_playlist"));

  std::string zip = MakeZip({
      {"repo/", ""},
      {"repo/README.md", "hello"},
      {"repo/BROKEN.bundle.json", "{not valid json"},
      {"repo/DUP.bundle.json", good1},
      {"repo/nested/DUP.bundle.json", good2},
      {"repo/OTHER.bundle.json", another},
  });

  auto pack = ConvertZipToBundlePack(zip);
  ASSERT_NE(pack, nullptr);
  ASSERT_EQ(pack->items_size(), 2);

  std::unordered_map<std::string, BundleFile> by_name;
  for (const auto& item : pack->items()) {
    by_name[item.name()] = item.file();
  }
  ASSERT_TRUE(by_name.contains("DUP"));
  ASSERT_TRUE(by_name.contains("OTHER"));
  EXPECT_FALSE(by_name.contains("BROKEN"));
  ASSERT_EQ(by_name["DUP"].playlists_size(), 1);
  EXPECT_EQ(by_name["DUP"].playlists(0).name(), "first_version");
  ASSERT_EQ(by_name["OTHER"].playlists_size(), 1);
  EXPECT_EQ(by_name["OTHER"].playlists(0).name(), "other_playlist");
}

TEST_F(BundleFunctionalTest, RenameScenarioUpdatesDynamicPlaylistsAndPersistsGuideReferences) {
  scenario_manager_->UpdateScenario("USER S1", DefaultScenarioDef());

  GuideDef guide_def;
  auto* section = guide_def.add_sections();
  section->add_playlists("USER S1 Levels");
  section->add_playlists("USER S1 cm360");
  section->add_guides("USER S1 Levels cm360");
  guide_manager_->UpdateGuide("GUIDE_BUNDLE MainGuide", guide_def);
  ASSERT_TRUE(bundle_manager_->SaveDirtyBundles());

  playlist_manager_->SetCurrentPlaylist("USER S1 Levels");
  auto run = playlist_manager_->GetCurrentRun();
  ASSERT_NE(run, nullptr);
  run->IncrementRunDone("USER S1 L1");

  ASSERT_TRUE(scenario_manager_->RenameScenario("USER S1", "USER S1Renamed"));
  ASSERT_TRUE(bundle_manager_->SaveDirtyBundles());

  EXPECT_EQ(playlist_manager_->current_playlist_name(), "USER S1Renamed Levels");
  auto current_run = playlist_manager_->GetCurrentRun();
  ASSERT_NE(current_run, nullptr);
  EXPECT_NE(current_run, run);
  EXPECT_EQ(current_run->playlist.name, "USER S1Renamed Levels");
  ASSERT_FALSE(current_run->progress_list.empty());
  EXPECT_EQ(current_run->progress_list[0].item.scenario(), "USER S1Renamed L1");
  EXPECT_EQ(current_run->progress_list[0].runs_done, 0);

  // Reload from disk to verify the updated guide bundle was persisted.
  bundle_manager_->LoadBundlesFromDisk();
  auto reloaded_guide = guide_manager_->GetGuide("GUIDE_BUNDLE MainGuide");
  ASSERT_TRUE(reloaded_guide.has_value());
  EXPECT_THAT(reloaded_guide->def.sections(0).playlists(),
              ElementsAre("USER S1Renamed Levels", "USER S1Renamed cm360"));
  EXPECT_THAT(reloaded_guide->def.sections(0).guides(), ElementsAre("USER S1Renamed Levels cm360"));
}
