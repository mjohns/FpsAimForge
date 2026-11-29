#include "aim/common/collections.h"

#include "aim/proto/guide.pb.h"
#include "aim/proto/scenario.pb.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

using namespace aim;

using ::protobuf_matchers::EqualsProto;
using ::testing::ElementsAre;

namespace {

GuideSection CreateGuideSection(std::vector<std::string> items) {
  GuideSection s;
  for (auto& item : items) {
    s.add_playlists(item);
  }
  return s;
}

}  // namespace

TEST(CollectionsTest, MoveRepeatedItem) {
  GuideSection section = CreateGuideSection({"1", "2", "3", "4"});

  MoveRepeatedItem(section.mutable_playlists(), 0, 0);
  EXPECT_THAT(section, EqualsProto(CreateGuideSection({"1", "2", "3", "4"})));

  MoveRepeatedItem(section.mutable_playlists(), 0, 4);
  EXPECT_THAT(section, EqualsProto(CreateGuideSection({"2", "3", "4", "1"})));

  MoveRepeatedItem(section.mutable_playlists(), 1, 3);
  EXPECT_THAT(section, EqualsProto(CreateGuideSection({"2", "4", "3", "1"})));

  MoveRepeatedItem(section.mutable_playlists(), -1, 3);
  EXPECT_THAT(section, EqualsProto(CreateGuideSection({"2", "4", "3", "1"})));
}

TEST(CollectionsTest, InsertAtIndexInteger) {
  ProfileListInfo info;
  InsertAtIndex(info.mutable_explicit_order(), 4, 0);
  EXPECT_THAT(info.explicit_order(), ElementsAre(4));

  InsertAtIndex(info.mutable_explicit_order(), 2, 0);
  EXPECT_THAT(info.explicit_order(), ElementsAre(2, 4));

  InsertAtIndex(info.mutable_explicit_order(), 5, 2);
  EXPECT_THAT(info.explicit_order(), ElementsAre(2, 4, 5));

  InsertAtIndex(info.mutable_explicit_order(), 3, 1);
  EXPECT_THAT(info.explicit_order(), ElementsAre(2, 3, 4, 5));

  InsertAtIndex(info.mutable_explicit_order(), 1, -1);
  EXPECT_THAT(info.explicit_order(), ElementsAre(1, 2, 3, 4, 5));

  InsertAtIndex(info.mutable_explicit_order(), 6, 10);
  EXPECT_THAT(info.explicit_order(), ElementsAre(1, 2, 3, 4, 5, 6));
}

TEST(CollectionsTest, InsertAtIndexMessage) {
  GuideSection section1;
  *section1.mutable_text() = "One";

  GuideSection section2;
  *section1.mutable_text() = "Two";

  GuideSection section3;
  *section1.mutable_text() = "Three";

  GuideDef guide;
  *guide.add_sections() = section1;
  *guide.add_sections() = section3;

  InsertAtIndex(guide.mutable_sections(), section2, 1);
  EXPECT_THAT(guide.sections(),
              ElementsAre(EqualsProto(section1), EqualsProto(section2), EqualsProto(section3)));
}

TEST(CollectionsTest, ClampIndexAndListUpdaterGuards) {
  std::vector<int> empty_vec;
  EXPECT_EQ(ClampIndex(empty_vec, 0), 0);
  EXPECT_EQ(ClampIndex(empty_vec, 5), 0);
  EXPECT_EQ(ClampIndex(empty_vec, -1), 0);

  ProfileListInfo info;
  info.add_explicit_order(10);
  info.add_explicit_order(20);
  info.add_explicit_order(30);
  info.add_explicit_order(40);

  // Copy an existing element by reference from RepeatedField (triggers reallocation safely).
  for (int i = 0; i < 16; ++i) {
    ListUpdater updater;
    updater.copy = 0;
    updater.Update(info.mutable_explicit_order());
  }
  EXPECT_EQ(info.explicit_order(0), 10);
  EXPECT_EQ(info.explicit_order(1), 10);

  // Out-of-bounds indices are ignored cleanly.
  ListUpdater oob;
  oob.remove = 1000;
  oob.Update(info.mutable_explicit_order());
  oob.remove = -1;
  oob.copy = 1000;
  oob.Update(info.mutable_explicit_order());
}
