#include "aim/common/files.h"

#include <filesystem>
#include <memory>
#include <string>

#include "aim/core/file_system.h"
#include "aim/core/settings_manager.h"
#include "gtest/gtest.h"

using namespace aim;

namespace {

std::filesystem::path MakeUniqueTempDir(const std::string& prefix) {
  auto dir = std::filesystem::temp_directory_path() / prefix;
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  return dir;
}

}  // namespace

TEST(FilesTest, IsSafeFileNameAcceptsNormalNames) {
  EXPECT_TRUE(IsSafeFileName("Default"));
  EXPECT_TRUE(IsSafeFileName("Dark Grid.png"));
  EXPECT_TRUE(IsSafeFileName("apa-hit-2.ogg"));
  EXPECT_TRUE(IsSafeFileName("Concrete Dark"));
  EXPECT_TRUE(IsSafeFileName("My_Theme_v1.0"));
  EXPECT_TRUE(IsSafeFileName("ascended_inner.png"));
}

TEST(FilesTest, IsSafeFileNameRejectsTraversalAndUnsafeNames) {
  EXPECT_FALSE(IsSafeFileName(""));
  EXPECT_FALSE(IsSafeFileName("."));
  EXPECT_FALSE(IsSafeFileName(".."));
  EXPECT_FALSE(IsSafeFileName("../secret"));
  EXPECT_FALSE(IsSafeFileName("..\\secret"));
  EXPECT_FALSE(IsSafeFileName("sub/file.json"));
  EXPECT_FALSE(IsSafeFileName("sub\\file.json"));
  EXPECT_FALSE(IsSafeFileName("/etc/passwd"));
  EXPECT_FALSE(IsSafeFileName("C:\\Windows\\win.ini"));
  EXPECT_FALSE(IsSafeFileName("C:relative"));
  EXPECT_FALSE(IsSafeFileName("\\\\attacker\\share\\evil.png"));
  EXPECT_FALSE(IsSafeFileName("bad*name.png"));
  EXPECT_FALSE(IsSafeFileName("bad?name.png"));
  EXPECT_FALSE(IsSafeFileName("bad\"name.png"));
  EXPECT_FALSE(IsSafeFileName("bad<name>.png"));
  EXPECT_FALSE(IsSafeFileName("bad|name.png"));
  EXPECT_FALSE(IsSafeFileName("trailing."));
  EXPECT_FALSE(IsSafeFileName("trailing "));
  EXPECT_FALSE(IsSafeFileName("CON"));
  EXPECT_FALSE(IsSafeFileName("nul.json"));
  EXPECT_FALSE(IsSafeFileName("COM1"));
  EXPECT_FALSE(IsSafeFileName("LPT9.txt"));
  EXPECT_FALSE(IsSafeFileName("bad\nname"));
  EXPECT_FALSE(IsSafeFileName(std::string("bad\0name", 8)));
}

TEST(FilesTest, ResolvePathUnderDirectory) {
  auto base = MakeUniqueTempDir("fpsaimforge_resolve_path_test");
  auto base_with_slash = base / "";

  auto ok1 = ResolvePathUnderDirectory(base, "bundles/bundles.json");
  ASSERT_TRUE(ok1.has_value());
  EXPECT_EQ(*ok1, (base / "bundles" / "bundles.json").lexically_normal());

  auto ok2 = ResolvePathUnderDirectory(base_with_slash, "db/aim.db");
  ASSERT_TRUE(ok2.has_value());
  EXPECT_EQ(*ok2, (base / "db" / "aim.db").lexically_normal());

  EXPECT_FALSE(ResolvePathUnderDirectory(base, "").has_value());
  EXPECT_FALSE(ResolvePathUnderDirectory(base, ".").has_value());
  EXPECT_FALSE(ResolvePathUnderDirectory(base, "..").has_value());
  EXPECT_FALSE(ResolvePathUnderDirectory(base, "../escape.json").has_value());
  EXPECT_FALSE(ResolvePathUnderDirectory(base, "bundles/../../escape.json").has_value());
  EXPECT_FALSE(ResolvePathUnderDirectory(base, "/etc/passwd").has_value());
  EXPECT_FALSE(ResolvePathUnderDirectory(base, "C:\\Windows\\win.ini").has_value());
  EXPECT_FALSE(ResolvePathUnderDirectory(base, "\\\\attacker\\share\\x.png").has_value());

  std::error_code ec;
  std::filesystem::remove_all(base, ec);
}

TEST(FilesTest, ResolveFileUnderDirectory) {
  auto base = MakeUniqueTempDir("fpsaimforge_resolve_file_test");

  auto ok = ResolveFileUnderDirectory(base, "Dark Grid.png");
  ASSERT_TRUE(ok.has_value());
  EXPECT_EQ(*ok, (base / "Dark Grid.png").lexically_normal());

  EXPECT_FALSE(ResolveFileUnderDirectory(base, "sub/Dark Grid.png").has_value());
  EXPECT_FALSE(ResolveFileUnderDirectory(base, "../escape.png").has_value());
  EXPECT_FALSE(ResolveFileUnderDirectory(base, "C:\\escape.png").has_value());
  EXPECT_FALSE(ResolveFileUnderDirectory(base, "\\\\attacker\\share\\x.png").has_value());

  std::error_code ec;
  std::filesystem::remove_all(base, ec);
}

TEST(FilesTest, FileSystemRejectsPathTraversal) {
  auto root = MakeUniqueTempDir("fpsaimforge_fs_test");
  FileSystem fs(root / "base", root / "user");

  EXPECT_FALSE(fs.GetUserDataPath("bundles/bundles.json").empty());
  EXPECT_FALSE(fs.GetBasePath("resources/themes").empty());

  EXPECT_TRUE(fs.GetUserDataPath("../escape.json").empty());
  EXPECT_TRUE(fs.GetUserDataPath("bundles/../../escape.json").empty());
  EXPECT_TRUE(fs.GetUserDataPath("C:\\Windows\\win.ini").empty());
  EXPECT_TRUE(fs.GetUserDataPath("\\\\attacker\\share\\file").empty());
  EXPECT_TRUE(fs.GetBasePath("../escape.json").empty());
  EXPECT_TRUE(fs.GetBasePath("/etc/passwd").empty());

  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

TEST(FilesTest, SettingsManagerRejectsThemeAndCrosshairTraversal) {
  auto root = MakeUniqueTempDir("fpsaimforge_settings_traversal_test");
  auto themes_dir = root / "themes";
  auto textures_dir = root / "textures";
  auto crosshairs_dir = root / "crosshairs";
  CreateDirectories(themes_dir);
  CreateDirectories(textures_dir);
  CreateDirectories(crosshairs_dir);

  // Place a sentinel JSON outside themes_dir / crosshairs_dir.
  Theme sentinel_theme;
  sentinel_theme.mutable_front_appearance()->mutable_texture()->set_texture_name("sentinel_secret");
  auto outside_json = root / "outside.json";
  ASSERT_TRUE(WriteJsonMessageToFile(outside_json, sentinel_theme));

  // Place a crafted theme whose reference attempts directory traversal.
  Theme evil_ref_theme;
  evil_ref_theme.set_reference("../outside");
  ASSERT_TRUE(WriteJsonMessageToFile(themes_dir / "EvilRef.json", evil_ref_theme));

  auto mgr = CreateSettingsManager(
      root / "settings.json", themes_dir, textures_dir, crosshairs_dir, nullptr, nullptr);

  // Traversal lookups must not read outside.json.
  EXPECT_FALSE(mgr->ThemeExists("../outside"));
  EXPECT_FALSE(mgr->CrosshairExists("../outside"));
  EXPECT_NE(mgr->GetTheme("../outside").front_appearance().texture().texture_name(),
            "sentinel_secret");
  EXPECT_NE(mgr->GetTheme("EvilRef").front_appearance().texture().texture_name(),
            "sentinel_secret");

  // Traversal saves, deletes, and renames must be rejected and leave outside.json untouched.
  Theme overwritten;
  overwritten.mutable_front_appearance()->mutable_texture()->set_texture_name("overwritten");
  EXPECT_FALSE(mgr->SaveTheme("../outside", overwritten));
  EXPECT_FALSE(mgr->DeleteTheme("../outside"));
  mgr->RenameTheme("../outside", "Stolen");
  EXPECT_FALSE(mgr->ThemeExists("Stolen"));

  Crosshair crosshair;
  EXPECT_FALSE(mgr->SaveCrosshair("../outside", crosshair));
  EXPECT_FALSE(mgr->DeleteCrosshair("../outside"));
  mgr->RenameCrosshair("../outside", "StolenCrosshair");
  EXPECT_FALSE(mgr->CrosshairExists("StolenCrosshair"));

  // Sentinel file must remain intact.
  ASSERT_TRUE(std::filesystem::exists(outside_json));
  Theme read_back;
  ASSERT_TRUE(ReadJsonMessageFromFile(outside_json, &read_back));
  EXPECT_EQ(read_back.front_appearance().texture().texture_name(), "sentinel_secret");

  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

TEST(FilesTest, ValidateExplorerFilePathRejectsUnsafeAndMissingPaths) {
  auto root = MakeUniqueTempDir("fpsaimforge_explorer_file_test");
  auto existing_file = root / "sample.txt";
  ASSERT_TRUE(WriteStringToFile(existing_file, "hello"));

  auto ok = ValidateExplorerFilePath(existing_file);
  ASSERT_TRUE(ok.has_value());
  EXPECT_TRUE(ok->is_absolute());
  EXPECT_EQ(*ok, std::filesystem::absolute(existing_file).lexically_normal().make_preferred());

  // Missing, empty, trailing separator, quotes, and control characters must be rejected.
  EXPECT_FALSE(ValidateExplorerFilePath("").has_value());
  EXPECT_FALSE(ValidateExplorerFilePath(root / "does_not_exist.txt").has_value());
  EXPECT_FALSE(ValidateExplorerFilePath(root / "").has_value());
  EXPECT_FALSE(ValidateExplorerFilePath(root / "bad\"quote.txt").has_value());
  EXPECT_FALSE(ValidateExplorerFilePath(root / "bad\nnewline.txt").has_value());
  EXPECT_FALSE(ValidateExplorerFilePath(std::filesystem::path(std::string("a\0b", 3))).has_value());

  EXPECT_FALSE(OpenFileInExplorer(""));
  EXPECT_FALSE(OpenFileInExplorer(root / "does_not_exist.txt"));
  EXPECT_FALSE(OpenFileInExplorer(root / "bad\"quote.txt"));

  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

TEST(FilesTest, ValidateExplorerFolderPathRequiresDirectory) {
  auto root = MakeUniqueTempDir("fpsaimforge_explorer_folder_test");
  auto sub_dir = root / "subdir";
  ASSERT_TRUE(CreateDirectories(sub_dir));
  auto regular_file = root / "not_a_dir.exe";
  ASSERT_TRUE(WriteStringToFile(regular_file, "payload"));

  auto ok = ValidateExplorerFolderPath(sub_dir);
  ASSERT_TRUE(ok.has_value());
  EXPECT_TRUE(ok->is_absolute());
  EXPECT_EQ(*ok, std::filesystem::absolute(sub_dir).lexically_normal().make_preferred());

  // Regular files, non-existent paths, empty paths, flag-like paths, and control chars must fail.
  EXPECT_FALSE(ValidateExplorerFolderPath("").has_value());
  EXPECT_FALSE(ValidateExplorerFolderPath(regular_file).has_value());
  EXPECT_FALSE(ValidateExplorerFolderPath(root / "missing_dir").has_value());
  EXPECT_FALSE(ValidateExplorerFolderPath("-a").has_value());
  EXPECT_FALSE(ValidateExplorerFolderPath("--help").has_value());
  EXPECT_FALSE(ValidateExplorerFolderPath(root / "bad\r\ndir").has_value());

  EXPECT_FALSE(OpenFolderInExplorer(""));
  EXPECT_FALSE(OpenFolderInExplorer(regular_file));
  EXPECT_FALSE(OpenFolderInExplorer(root / "missing_dir"));
  EXPECT_FALSE(OpenFolderInExplorer("-a"));

  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

TEST(FilesTest, MoveFileToTrashHandlesMissingAndEmptyPathsSafely) {
  EXPECT_NO_THROW(MoveFileToTrash(""));
  auto root = MakeUniqueTempDir("fpsaimforge_trash_missing_test");
  EXPECT_NO_THROW(MoveFileToTrash(root / "nonexistent_file.txt"));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

TEST(FilesTest, FilesystemHelpersDoNotThrowOnInvalidOrNonDirectoryPaths) {
  auto root = MakeUniqueTempDir("fpsaimforge_nonthrowing_fs_test");
  auto regular_file = root / "file.txt";
  ASSERT_TRUE(WriteStringToFile(regular_file, "data"));

  // Passing a regular file or invalid path to GetMostRecentUpdateTime must not throw.
  EXPECT_NO_THROW({
    EXPECT_FALSE(GetMostRecentUpdateTime(regular_file).has_value());
    EXPECT_FALSE(GetMostRecentUpdateTime(root / "missing").has_value());
    EXPECT_FALSE(GetMostRecentUpdateTime(root / "bad*path?<>|").has_value());
  });

  // Reading missing or invalid-character paths must not throw.
  EXPECT_NO_THROW({
    EXPECT_FALSE(ReadFileContentAsString(root / "bad*path?<>|").has_value());
    Theme theme;
    EXPECT_FALSE(ReadBinaryMessageFromFile(root / "bad*path?<>|", &theme));
  });

  // SettingsManager directory listing on non-existent / file / invalid paths must not throw.
  auto mgr = CreateSettingsManager(root / "settings.json",
                                   regular_file,
                                   root / "bad*textures?<>|",
                                   root / "missing_crosshairs",
                                   nullptr,
                                   nullptr);
  EXPECT_NO_THROW({
    EXPECT_TRUE(mgr->ListThemes().empty());
    EXPECT_TRUE(mgr->ListTextures().empty());
    EXPECT_TRUE(mgr->ListCrosshairs().empty());
  });

  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

TEST(FilesTest, SafePathHelpersWorkAndNeverThrow) {
  auto root = MakeUniqueTempDir("fpsaimforge_safe_path_helpers_test");
  auto sub_dir = root / "subdir";
  auto file_a = root / "a.txt";
  auto file_b = root / "b.json";
  auto missing = root / "missing.txt";
  auto invalid = root / "bad*name?<>|";

  ASSERT_TRUE(CreateDirectories(sub_dir));
  ASSERT_TRUE(WriteStringToFile(file_a, "alpha"));
  ASSERT_TRUE(WriteStringToFile(file_b, "{}"));

  EXPECT_TRUE(PathExists(root));
  EXPECT_TRUE(PathExists(file_a));
  EXPECT_FALSE(PathExists(missing));
  EXPECT_FALSE(PathExists(invalid));

  EXPECT_TRUE(PathIsDirectory(root));
  EXPECT_TRUE(PathIsDirectory(sub_dir));
  EXPECT_FALSE(PathIsDirectory(file_a));
  EXPECT_FALSE(PathIsDirectory(missing));
  EXPECT_FALSE(PathIsDirectory(invalid));

  EXPECT_TRUE(PathIsRegularFile(file_a));
  EXPECT_FALSE(PathIsRegularFile(root));
  EXPECT_FALSE(PathIsRegularFile(sub_dir));
  EXPECT_FALSE(PathIsRegularFile(missing));
  EXPECT_FALSE(PathIsRegularFile(invalid));

  EXPECT_TRUE(GetLastWriteTime(file_a).has_value());
  EXPECT_FALSE(GetLastWriteTime(missing).has_value());
  EXPECT_FALSE(GetLastWriteTime(invalid).has_value());

  EXPECT_EQ(PathToUtf8(file_a.filename()), "a.txt");

  // ListFilesInDirectory returns only regular files and ignores subdirectories/errors.
  auto listed = ListFilesInDirectory(root);
  EXPECT_EQ(listed.size(), 2);
  EXPECT_TRUE(ListFilesInDirectory(file_a).empty());
  EXPECT_TRUE(ListFilesInDirectory(missing).empty());
  EXPECT_TRUE(ListFilesInDirectory(invalid).empty());

  EXPECT_TRUE(RemoveFile(file_a));
  EXPECT_FALSE(PathExists(file_a));
  EXPECT_FALSE(RemoveFile(file_a));
  EXPECT_FALSE(RemoveFile(invalid));

  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}
