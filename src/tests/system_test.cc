#include "aim/common/system.h"

#include <string>

#include "gtest/gtest.h"

using namespace aim;

TEST(SystemTest, IsValidBrowserUrlAcceptsHttpAndHttpsUrls) {
  EXPECT_TRUE(IsValidBrowserUrl("https://github.com/mjohns/FpsAimForgeBundles"));
  EXPECT_TRUE(IsValidBrowserUrl("http://example.com"));
  EXPECT_TRUE(IsValidBrowserUrl("HTTPS://EXAMPLE.COM/path?a=1&b=2#section"));
  EXPECT_TRUE(IsValidBrowserUrl("https://www.reddit.com/r/FpsAimForge/"));
  EXPECT_TRUE(IsValidBrowserUrl("https://www.youtube.com/@FpsAimForge"));
  EXPECT_TRUE(IsValidBrowserUrl("https://discord.gg/R8Bsf8y8T"));
  EXPECT_TRUE(IsValidBrowserUrl("http://localhost:8080/test"));
  EXPECT_TRUE(IsValidBrowserUrl("https://[::1]:8443/path"));
  EXPECT_TRUE(IsValidBrowserUrl("https://[2001:db8::1]/"));
}

TEST(SystemTest, IsValidBrowserUrlRejectsUnsafeSchemesAndPayloads) {
  EXPECT_FALSE(IsValidBrowserUrl(""));
  EXPECT_FALSE(IsValidBrowserUrl("   "));
  EXPECT_FALSE(IsValidBrowserUrl("calc.exe"));
  EXPECT_FALSE(IsValidBrowserUrl("C:\\Windows\\System32\\cmd.exe"));
  EXPECT_FALSE(IsValidBrowserUrl("\\\\attacker\\share\\payload.exe"));
  EXPECT_FALSE(IsValidBrowserUrl("file:///etc/passwd"));
  EXPECT_FALSE(IsValidBrowserUrl("file:///C:/Windows/win.ini"));
  EXPECT_FALSE(IsValidBrowserUrl("javascript:alert(1)"));
  EXPECT_FALSE(IsValidBrowserUrl("ms-msdt:/id PCWDiagnostic"));
  EXPECT_FALSE(IsValidBrowserUrl("search-ms:query=test"));
  EXPECT_FALSE(IsValidBrowserUrl("-a Calculator"));
  EXPECT_FALSE(IsValidBrowserUrl("--help"));
}

TEST(SystemTest, IsValidBrowserUrlRejectsMalformedAuthoritiesAndControlChars) {
  EXPECT_FALSE(IsValidBrowserUrl("https://"));
  EXPECT_FALSE(IsValidBrowserUrl("http://"));
  EXPECT_FALSE(IsValidBrowserUrl("https:///etc/passwd"));
  EXPECT_FALSE(IsValidBrowserUrl("https://?query=1"));
  EXPECT_FALSE(IsValidBrowserUrl("https://#frag"));
  EXPECT_FALSE(IsValidBrowserUrl("https://user:pass@example.com"));
  EXPECT_FALSE(IsValidBrowserUrl("https://.example.com"));
  EXPECT_FALSE(IsValidBrowserUrl("https://example.com."));
  EXPECT_FALSE(IsValidBrowserUrl("https://example..com"));
  EXPECT_FALSE(IsValidBrowserUrl("https://-example.com"));
  EXPECT_FALSE(IsValidBrowserUrl("https://example.com:0"));
  EXPECT_FALSE(IsValidBrowserUrl("https://example.com:65536"));
  EXPECT_FALSE(IsValidBrowserUrl("https://example.com:abc"));
  EXPECT_FALSE(IsValidBrowserUrl("https://example.com:"));
  EXPECT_FALSE(IsValidBrowserUrl("https://[::1"));
  EXPECT_FALSE(IsValidBrowserUrl("https://[]"));
  EXPECT_FALSE(IsValidBrowserUrl(" https://example.com"));
  EXPECT_FALSE(IsValidBrowserUrl("https://example.com/foo bar"));
  EXPECT_FALSE(IsValidBrowserUrl("https://example.com/foo\"bar"));
  EXPECT_FALSE(IsValidBrowserUrl("https://example.com\\foo"));
  EXPECT_FALSE(IsValidBrowserUrl("https://example.com/foo\r\nbar"));
  EXPECT_FALSE(IsValidBrowserUrl(std::string("https://example.com/\0calc.exe", 29)));
}

TEST(SystemTest, OpenUrlInBrowserRejectsInvalidUrls) {
  EXPECT_FALSE(OpenUrlInBrowser(""));
  EXPECT_FALSE(OpenUrlInBrowser("calc.exe"));
  EXPECT_FALSE(OpenUrlInBrowser("file:///etc/passwd"));
  EXPECT_FALSE(OpenUrlInBrowser("\\\\attacker\\share\\payload.exe"));
  EXPECT_FALSE(OpenUrlInBrowser("-a Calculator"));
}
