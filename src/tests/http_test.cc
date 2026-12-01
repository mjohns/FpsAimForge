#include "aim/common/http.h"

#include <cstdint>
#include <limits>
#include <string>

#include "gmock/gmock.h"
#include "gtest/gtest.h"

using namespace aim;

using ::testing::Eq;
using ::testing::Optional;
using ::testing::StrEq;

TEST(HttpTest, ParseEtagFromHeader) {
  EXPECT_THAT(ParseEtagFromHeader("etag: abcd"), Optional(StrEq("abcd")));
  EXPECT_THAT(ParseEtagFromHeader("etag:  abcd"), Optional(StrEq("abcd")));
  EXPECT_THAT(ParseEtagFromHeader("etag:abcd"), Optional(StrEq("abcd")));
  EXPECT_THAT(ParseEtagFromHeader("etag:abcd "), Optional(StrEq("abcd")));
  EXPECT_THAT(ParseEtagFromHeader("etag:abcd\n"), Optional(StrEq("abcd")));
  EXPECT_THAT(ParseEtagFromHeader("ETAG:abcd\n"), Optional(StrEq("abcd")));
  EXPECT_THAT(ParseEtagFromHeader("ETAG: \"abcd\""), Optional(StrEq("\"abcd\"")));
  EXPECT_THAT(ParseEtagFromHeader("ETAG: W/\"abcd\""), Optional(StrEq("W/\"abcd\"")));
  EXPECT_THAT(ParseEtagFromHeader("etag:  "), Eq(std::nullopt));
  EXPECT_THAT(ParseEtagFromHeader("etag:"), Eq(std::nullopt));
  EXPECT_THAT(ParseEtagFromHeader("bad"), Eq(std::nullopt));
  EXPECT_THAT(ParseEtagFromHeader(""), Eq(std::nullopt));
}

TEST(HttpTest, MakeEtagHeader) {
  EXPECT_THAT(MakeEtagHeader(" abcd"), StrEq("If-None-Match: \"abcd\""));
  EXPECT_THAT(MakeEtagHeader(" \"abcd\""), StrEq("If-None-Match: \"abcd\""));
  EXPECT_THAT(MakeEtagHeader("W/\"abcd\""), StrEq("If-None-Match: W/\"abcd\""));
}

TEST(HttpTest, IsValidDownloadUrl) {
  EXPECT_TRUE(IsValidDownloadUrl("https://api.github.com/repos/mjohns/FpsAimForgeBundles"));
  EXPECT_TRUE(IsValidDownloadUrl("http://localhost:8080/pack.zip"));

  EXPECT_FALSE(IsValidDownloadUrl(""));
  EXPECT_FALSE(IsValidDownloadUrl("file:///etc/passwd"));
  EXPECT_FALSE(IsValidDownloadUrl("ftp://example.com/file.zip"));
  EXPECT_FALSE(IsValidDownloadUrl("gopher://example.com/1"));
  EXPECT_FALSE(IsValidDownloadUrl("smb://attacker/share/pack.zip"));
  EXPECT_FALSE(IsValidDownloadUrl("https://example.com/a b"));
}

TEST(HttpTest, ComputeSafeDownloadReserveSize) {
  EXPECT_THAT(ComputeSafeDownloadReserveSize(0), Optional(Eq(0u)));
  EXPECT_THAT(ComputeSafeDownloadReserveSize(1024), Optional(Eq(1024u)));
  EXPECT_THAT(ComputeSafeDownloadReserveSize(kMaxHttpPreReserveBytes),
              Optional(Eq(kMaxHttpPreReserveBytes)));
  // Valid Content-Length larger than pre-reserve cap should be clamped, not pre-allocated in full.
  EXPECT_THAT(ComputeSafeDownloadReserveSize(50ULL * 1024ULL * 1024ULL),
              Optional(Eq(kMaxHttpPreReserveBytes)));
  EXPECT_THAT(ComputeSafeDownloadReserveSize(kMaxHttpDownloadBytes),
              Optional(Eq(kMaxHttpPreReserveBytes)));

  // Content-Length above max download limit must be rejected (including 4 GiB / >4 GiB).
  EXPECT_THAT(ComputeSafeDownloadReserveSize(kMaxHttpDownloadBytes + 1), Eq(std::nullopt));
  EXPECT_THAT(ComputeSafeDownloadReserveSize(std::numeric_limits<uint32_t>::max()),
              Eq(std::nullopt));
  EXPECT_THAT(ComputeSafeDownloadReserveSize(5ULL * 1024ULL * 1024ULL * 1024ULL), Eq(std::nullopt));
}

TEST(HttpTest, AppendDownloadChunkEnforcesCap) {
  std::string content;
  EXPECT_TRUE(AppendDownloadChunk(&content, "hello", 5, 10));
  EXPECT_EQ(content, "hello");
  EXPECT_TRUE(AppendDownloadChunk(&content, "world", 5, 10));
  EXPECT_EQ(content, "helloworld");

  // One more byte exceeds cap and clears content.
  EXPECT_FALSE(AppendDownloadChunk(&content, "!", 1, 10));
  EXPECT_TRUE(content.empty());

  // Overflowing chunk_size must also be rejected cleanly.
  EXPECT_TRUE(AppendDownloadChunk(&content, "ab", 2, 10));
  EXPECT_FALSE(AppendDownloadChunk(&content, "x", std::numeric_limits<size_t>::max(), 10));
  EXPECT_TRUE(content.empty());
}

TEST(HttpTest, DownloadFileRejectsUnsafeProtocolsAndResetsOutput) {
  FileDownload download;
  download.content = "stale_content";
  download.etag = "stale_etag";
  download.content_unchanged = true;

  EXPECT_FALSE(DownloadFile("file:///etc/passwd", {}, &download));
  EXPECT_TRUE(download.content.empty());
  EXPECT_TRUE(download.etag.empty());
  EXPECT_FALSE(download.content_unchanged);

  EXPECT_FALSE(DownloadFile("ftp://example.com/archive.zip", {}, &download));
  EXPECT_FALSE(DownloadFile("", {}, &download));
  EXPECT_FALSE(DownloadFile("https://example.com", {}, nullptr));
}
