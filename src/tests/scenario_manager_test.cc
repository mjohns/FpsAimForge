#include "aim/core/scenario_manager.h"

#include <optional>
#include <utility>
#include <vector>

#include "aim/proto/scenario.pb.h"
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

namespace {

ScenarioDef MakeSimpleScenario(float speed = 1.0f, float duration = 60.0f) {
  ScenarioDef def;
  def.set_duration_seconds(duration);
  def.mutable_target_def()->add_profiles()->set_speed(speed);
  return def;
}

}  // namespace

TEST(ScenarioManagerTest, GetEvaluatedScenarioDef_SelfReference) {
  auto mgr = CreateScenarioManager();

  std::string name = "Scenario 1";

  ScenarioDef def;
  def.mutable_reference_def()->set_scenario_name(name);

  mgr->UpdateScenario(name, def);

  auto maybe_def = mgr->GetEvaluatedScenarioDef(name);
  ASSERT_THAT(maybe_def, Eq(std::nullopt));

  maybe_def = mgr->GetEvaluatedScenarioDef("Scenario 1 L2");
  ASSERT_THAT(maybe_def, Eq(std::nullopt));
}

TEST(ScenarioManagerTest, GetEvaluatedScenarioDef_SelfReferenceWithDynamicSuffix) {
  auto mgr = CreateScenarioManager();

  std::string name = "Scenario 1";

  ScenarioDef def;
  def.mutable_reference_def()->set_scenario_name("Scenario 1 40s");

  mgr->UpdateScenario(name, def);

  auto maybe_def = mgr->GetEvaluatedScenarioDef(name);
  ASSERT_THAT(maybe_def, Eq(std::nullopt));
}

TEST(ScenarioManagerTest, RenameScenario_MissingOldNameReturnsFalseAndDoesNotNotifyListeners) {
  auto mgr = CreateScenarioManager();
  int listener_calls = 0;
  mgr->RegisterRenameListener([&](const std::string&, const std::string&) { ++listener_calls; });
  mgr->ClearDirtyBundles();

  EXPECT_FALSE(mgr->RenameScenario("B Missing", "B New"));
  EXPECT_EQ(listener_calls, 0);
  EXPECT_THAT(mgr->GetDirtyBundles(), IsEmpty());
}

TEST(ScenarioManagerTest, GetReferencingScenarios_IgnoresNonReferenceScenarios) {
  auto mgr = CreateScenarioManager();
  ScenarioDef def;
  def.mutable_room()->mutable_simple_room()->set_height(10);
  mgr->UpdateScenario("B S1", def);
  mgr->UpdateScenario("B S2", def);

  EXPECT_THAT(mgr->GetReferencingScenarios(""), IsEmpty());
}

TEST(ScenarioManagerTest, GetReferencingScenarios_MatchesDirectAndDynamicSuffixReferences) {
  auto mgr = CreateScenarioManager();
  mgr->UpdateScenario("B Base", MakeSimpleScenario());
  mgr->UpdateScenario("B Other", MakeSimpleScenario());

  ScenarioDef ref1;
  ref1.mutable_reference_def()->set_scenario_name("B Base");
  mgr->UpdateScenario("B RefDirect", ref1);

  ScenarioDef ref2;
  ref2.mutable_reference_def()->set_scenario_name("B Base L2 30cm");
  mgr->UpdateScenario("B2 RefSuffix", ref2);

  ScenarioDef ref3;
  ref3.mutable_reference_def()->set_scenario_name("B Other");
  mgr->UpdateScenario("B RefOther", ref3);

  EXPECT_THAT(mgr->GetReferencingScenarios("B Base"),
              UnorderedElementsAre("B RefDirect", "B2 RefSuffix"));
  EXPECT_THAT(mgr->GetReferencingScenarios("B Base L5 25cm"),
              UnorderedElementsAre("B RefDirect", "B2 RefSuffix"));
  EXPECT_THAT(mgr->GetReferencingScenarios("B Other"), ElementsAre("B RefOther"));
  EXPECT_THAT(mgr->GetReferencingScenarios("B Missing"), IsEmpty());
}

TEST(ScenarioManagerTest, GetEvaluatedScenarioDef_MultiHopReferencesCyclesAndMissing) {
  auto mgr = CreateScenarioManager();

  EXPECT_EQ(mgr->GetEvaluatedScenarioDef("B Missing"), std::nullopt);

  ScenarioDef base = MakeSimpleScenario(/*speed=*/2.0f, /*duration=*/60.0f);
  base.mutable_level_overrides()->set_speed_multiplier(2.0f);
  mgr->UpdateScenario("B Base", base);

  ScenarioDef mid;
  mid.mutable_reference_def()->set_scenario_name("B Base");
  mid.mutable_overrides()->set_speed_multiplier(3.0f);
  mgr->UpdateScenario("B Mid", mid);

  ScenarioDef top;
  top.mutable_reference_def()->set_scenario_name("B Mid");
  top.mutable_overrides()->set_speed_multiplier(2.0f);
  mgr->UpdateScenario("B Top", top);

  auto eval_top = mgr->GetEvaluatedScenarioDef("B Top 40s");
  ASSERT_TRUE(eval_top.has_value());
  EXPECT_FLOAT_EQ(eval_top->duration_seconds(), 40.0f);
  ASSERT_EQ(eval_top->target_def().profiles_size(), 1);
  EXPECT_FLOAT_EQ(eval_top->target_def().profiles(0).speed(), 12.0f);

  // Broken reference returns nullopt.
  ScenarioDef broken;
  broken.mutable_reference_def()->set_scenario_name("B DoesNotExist");
  mgr->UpdateScenario("B Broken", broken);
  EXPECT_EQ(mgr->GetEvaluatedScenarioDef("B Broken"), std::nullopt);

  // Indirect cycle A -> B -> A returns nullopt.
  ScenarioDef cycle_a;
  cycle_a.mutable_reference_def()->set_scenario_name("B CycleB");
  ScenarioDef cycle_b;
  cycle_b.mutable_reference_def()->set_scenario_name("B CycleA");
  mgr->UpdateScenario("B CycleA", cycle_a);
  mgr->UpdateScenario("B CycleB", cycle_b);
  EXPECT_EQ(mgr->GetEvaluatedScenarioDef("B CycleA"), std::nullopt);
  EXPECT_EQ(mgr->GetEvaluatedScenarioDef("B CycleB"), std::nullopt);
}

TEST(ScenarioManagerTest, AutoGeneratedPokePlaylistsAndGuides) {
  auto mgr = CreateScenarioManager();

  ScenarioDef click_single = MakeSimpleScenario();
  click_single.mutable_shot_type()->set_click_single(true);
  click_single.mutable_level_overrides()->set_speed_multiplier(1.5f);
  mgr->UpdateScenario("B Click", click_single);

  ScenarioDef ref_to_click;
  ref_to_click.mutable_reference_def()->set_scenario_name("B Click");
  mgr->UpdateScenario("B ClickRef", ref_to_click);

  ScenarioDef tracking = MakeSimpleScenario();
  tracking.mutable_shot_type()->set_tracking_invincible(true);
  mgr->UpdateScenario("B Track", tracking);

  EXPECT_THAT(*mgr->scenario_names(),
              ElementsAre("B Click", "B Click Poke", "B ClickRef", "B ClickRef Poke", "B Track"));

  // Every scenario gets a cm360 playlist; scenarios with level_overrides also get Levels playlist
  // and Levels cm360 guide.
  EXPECT_THAT(*mgr->scenario_playlist_names(),
              ElementsAre("B Click cm360",
                          "B Click Levels",
                          "B Click Poke cm360",
                          "B Click Poke Levels",
                          "B ClickRef cm360",
                          "B ClickRef Levels",
                          "B ClickRef Poke cm360",
                          "B ClickRef Poke Levels",
                          "B Track cm360"));

  EXPECT_THAT(*mgr->scenario_guide_names(),
              ElementsAre("B Click Levels cm360",
                          "B Click Poke Levels cm360",
                          "B ClickRef Levels cm360",
                          "B ClickRef Poke Levels cm360"));

  // AddScenariosForBundle must omit dynamic "Poke" variants and only include the requested bundle.
  BundleFile bundle_file;
  mgr->AddScenariosForBundle("B", &bundle_file);
  ASSERT_EQ(bundle_file.scenarios_size(), 3);
  EXPECT_EQ(bundle_file.scenarios(0).name(), "Click");
  EXPECT_EQ(bundle_file.scenarios(1).name(), "ClickRef");
  EXPECT_EQ(bundle_file.scenarios(2).name(), "Track");
}

TEST(ScenarioManagerTest, SaveWithUniqueNameDeleteAndBundleRelativeNames) {
  auto mgr = CreateScenarioManager();

  EXPECT_EQ(mgr->SaveScenarioWithUniqueName("B Alpha", MakeSimpleScenario(1.0f)), "B Alpha");
  EXPECT_EQ(mgr->SaveScenarioWithUniqueName("B Alpha", MakeSimpleScenario(2.0f)), "B Alpha (1)");
  EXPECT_EQ(mgr->SaveScenarioWithUniqueName("B Alpha", MakeSimpleScenario(3.0f)), "B Alpha (2)");
  EXPECT_EQ(mgr->SaveScenarioWithUniqueName("B2 Alpha", MakeSimpleScenario(4.0f)), "B2 Alpha");

  // GetAllRelativeNamesInBundle must not conflate bundle prefix "B" with "B2".
  EXPECT_THAT(mgr->GetAllRelativeNamesInBundle("B"),
              ElementsAre("Alpha", "Alpha (1)", "Alpha (2)"));
  EXPECT_THAT(mgr->GetAllRelativeNamesInBundle("B2"), ElementsAre("Alpha"));

  mgr->ClearDirtyBundles();
  mgr->DeleteScenario("B Alpha (1)");
  EXPECT_FALSE(mgr->GetScenario("B Alpha (1)").has_value());
  EXPECT_THAT(mgr->GetAllRelativeNamesInBundle("B"), ElementsAre("Alpha", "Alpha (2)"));
  EXPECT_THAT(mgr->GetDirtyBundles(), ElementsAre("B"));
}

TEST(ScenarioManagerTest, RenameScenarioUpdatesReferencesCurrentScenarioListenersAndDirtyBundles) {
  auto mgr = CreateScenarioManager();
  mgr->UpdateScenario("B1 S1", MakeSimpleScenario(5.0f));
  mgr->UpdateScenario("B1 Existing", MakeSimpleScenario(6.0f));

  ScenarioDef ref_in_b2;
  ref_in_b2.mutable_reference_def()->set_scenario_name("B1 S1 L3 25cm");
  mgr->UpdateScenario("B2 Ref", ref_in_b2);

  ASSERT_TRUE(mgr->SetCurrentScenario("B1 S1"));
  mgr->ClearDirtyBundles();

  std::vector<std::pair<std::string, std::string>> listener_events;
  mgr->RegisterRenameListener([&](const std::string& old_name, const std::string& new_name) {
    listener_events.emplace_back(old_name, new_name);
  });

  // Same name and collision with existing name must fail without side effects.
  EXPECT_FALSE(mgr->RenameScenario("B1 S1", "B1 S1"));
  EXPECT_FALSE(mgr->RenameScenario("B1 S1", "B1 Existing"));
  EXPECT_THAT(listener_events, IsEmpty());
  EXPECT_THAT(mgr->GetDirtyBundles(), IsEmpty());

  // Valid cross-bundle rename updates map, current scenario, referencing scenarios, listeners, and
  // dirty bundles.
  ASSERT_TRUE(mgr->RenameScenario("B1 S1", "B3 S1Renamed"));
  EXPECT_FALSE(mgr->GetScenario("B1 S1").has_value());
  EXPECT_TRUE(mgr->GetScenario("B3 S1Renamed").has_value());
  EXPECT_EQ(mgr->GetCurrentScenarioName(), "B3 S1Renamed");
  EXPECT_THAT(listener_events, ElementsAre(Pair("B1 S1", "B3 S1Renamed")));
  EXPECT_THAT(mgr->GetDirtyBundles(), UnorderedElementsAre("B1", "B2", "B3"));

  auto updated_ref = mgr->GetScenario("B2 Ref");
  ASSERT_TRUE(updated_ref.has_value());
  EXPECT_EQ(updated_ref->unevaluated_def.reference_def().scenario_name(), "B3 S1Renamed L3 25cm");
}

TEST(ScenarioManagerTest, CurrentScenarioAndReloadLifecycle) {
  auto mgr = CreateScenarioManager();

  EXPECT_FALSE(mgr->has_running_scenario());
  EXPECT_EQ(mgr->GetCurrentRunningScenario(), nullptr);
  EXPECT_FALSE(mgr->SetCurrentScenario("B Missing"));
  EXPECT_EQ(mgr->GetCurrentScenarioName(), "B Missing");
  EXPECT_FALSE(mgr->GetCurrentScenario().has_value());

  BundleFile bundle;
  auto* s = bundle.add_scenarios();
  s->set_name("Loaded");
  *s->mutable_def() = MakeSimpleScenario(7.0f);

  mgr->StartReload();
  mgr->LoadScenariosFromBundle("B", bundle);
  mgr->FinishReload();

  EXPECT_THAT(*mgr->scenario_names(), ElementsAre("B Loaded"));
  EXPECT_TRUE(mgr->SetCurrentScenario("B Loaded L2"));
  auto current = mgr->GetCurrentScenario();
  ASSERT_TRUE(current.has_value());
  EXPECT_EQ(current->name, "B Loaded L2");

  mgr->ClearCurrentScenario();
  EXPECT_EQ(mgr->GetCurrentScenarioName(), "");
  EXPECT_FALSE(mgr->GetCurrentScenario().has_value());

  // Reloading with empty bundles clears previous scenarios.
  mgr->StartReload();
  mgr->FinishReload();
  EXPECT_THAT(*mgr->scenario_names(), IsEmpty());
}
