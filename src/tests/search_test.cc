#include "aim/common/search.h"

#include "gtest/gtest.h"

using namespace aim;

TEST(SearchTest, StringMatchesSearch) {
  std::string name = "AF Test ScenarioFoo";
  EXPECT_TRUE(StringMatchesSearch(name, GetSearchWords("A")));
  EXPECT_TRUE(StringMatchesSearch(name, GetSearchWords("tes A fo")));
  EXPECT_TRUE(StringMatchesSearch(name, GetSearchWords(" te ")));
  EXPECT_FALSE(StringMatchesSearch(name, GetSearchWords("A bjk")));
  EXPECT_FALSE(StringMatchesSearch(name, GetSearchWords("afa")));

  EXPECT_TRUE(StringMatchesSearch(name, GetSearchWords("A foo")));
  EXPECT_TRUE(StringMatchesSearch(name, GetSearchWords("A foo -")));
  EXPECT_TRUE(StringMatchesSearch(name, GetSearchWords("A -nomatch")));
  EXPECT_FALSE(StringMatchesSearch(name, GetSearchWords("A -foo")));

  // Multi-segment camelCase should not bleed subsequent words into earlier segments.
  std::string camel = "AF AlphaBetaGamma";
  EXPECT_TRUE(StringMatchesSearch(camel, GetSearchWords("beta")));
  EXPECT_TRUE(StringMatchesSearch(camel, GetSearchWords("gamma")));
  EXPECT_FALSE(StringMatchesSearch(camel, GetSearchWords("betag")));

  // Non-ASCII UTF-8 bytes should not trigger cctype UB.
  EXPECT_TRUE(FuzzyMatch("Café Scenario", "caf"));
  EXPECT_TRUE(StringMatchesSearch("AF CaféAlphaBeta", GetSearchWords("beta")));
  EXPECT_TRUE(StringMatchesSearch("AF CaféTest", GetSearchWords("caf")));
}
