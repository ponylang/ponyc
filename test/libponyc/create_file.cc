#include <gtest/gtest.h>
#include <platform.h>

#include "../../src/common/create_file.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

#ifdef PLATFORM_IS_POSIX_BASED
#  include <sys/stat.h>
#  include <unistd.h>
#else
#  include <io.h>
#  define close _close
#endif

namespace fs = std::filesystem;

class CreateFileTest : public testing::Test
{
protected:
  fs::path dir;

  void SetUp() override
  {
    const testing::TestInfo* info =
      testing::UnitTest::GetInstance()->current_test_info();

    dir = fs::path(testing::TempDir()) /
      (std::string("ponyint_create_file_") + info->name());

    std::error_code ec;
    fs::permissions(dir, fs::perms::owner_all, fs::perm_options::add, ec);
    fs::remove_all(dir, ec);
    ASSERT_TRUE(fs::create_directories(dir));
  }

  void TearDown() override
  {
    std::error_code ec;
    fs::permissions(dir, fs::perms::owner_all, fs::perm_options::add, ec);
    fs::remove_all(dir, ec);
  }

  static void write_text(const fs::path& path, const char* text)
  {
    FILE* f = fopen(path.string().c_str(), "wb");
    ASSERT_NE(nullptr, f);
    fputs(text, f);
    ASSERT_EQ(0, fclose(f));
  }

  static std::string read_text(const fs::path& path)
  {
    FILE* f = fopen(path.string().c_str(), "rb");
    if(f == nullptr)
      return "<missing>";

    std::string out;
    char buf[256];
    size_t n;
    while((n = fread(buf, 1, sizeof(buf), f)) > 0)
      out.append(buf, n);

    fclose(f);
    return out;
  }

  // Create name with the helper and write "NEW" through it. The name must then
  // be a regular file, not a link, that holds "NEW".
  static void create_and_check(const fs::path& name)
  {
    FILE* f = ponyint_create_file(name.string().c_str(), 0666,
      PONY_CREATE_BINARY);
    ASSERT_NE(nullptr, f) << strerror(errno);
    fputs("NEW", f);
    ASSERT_EQ(0, fclose(f));

    EXPECT_FALSE(fs::is_symlink(fs::symlink_status(name)));
    EXPECT_TRUE(fs::is_regular_file(fs::symlink_status(name)));
    EXPECT_EQ(1u, fs::hard_link_count(name));
    EXPECT_EQ("NEW", read_text(name));
  }
};

TEST_F(CreateFileTest, ReplacesAnExistingFile)
{
  fs::path name = dir / "out";
  write_text(name, "OLD CONTENTS THAT ARE LONGER");

  create_and_check(name);
}

TEST_F(CreateFileTest, ReplacesASymlinkWithoutWritingThroughIt)
{
  fs::path victim = dir / "victim";
  fs::path name = dir / "out";
  write_text(victim, "ORIGINAL");

  std::error_code ec;
  fs::create_symlink(victim, name, ec);
  if(ec)
    GTEST_SKIP() << "can't create a symlink here: " << ec.message();

  create_and_check(name);
  EXPECT_EQ("ORIGINAL", read_text(victim));
}

TEST_F(CreateFileTest, ReplacesADanglingSymlink)
{
  fs::path target = dir / "absent";
  fs::path name = dir / "out";

  std::error_code ec;
  fs::create_symlink(target, name, ec);
  if(ec)
    GTEST_SKIP() << "can't create a symlink here: " << ec.message();

  create_and_check(name);
  EXPECT_FALSE(fs::exists(fs::symlink_status(target)));
}

TEST_F(CreateFileTest, ReplacesAHardLinkWithoutWritingThroughIt)
{
  fs::path victim = dir / "victim";
  fs::path name = dir / "out";
  write_text(victim, "ORIGINAL");
  fs::create_hard_link(victim, name);

  create_and_check(name);
  EXPECT_EQ("ORIGINAL", read_text(victim));
}

TEST_F(CreateFileTest, FailsOnADirectory)
{
  fs::path name = dir / "out";
  ASSERT_TRUE(fs::create_directory(name));

  int fd = ponyint_create_file_fd(name.string().c_str(), 0666,
    PONY_CREATE_BINARY);
  int err = errno;

  if(fd != -1)
    close(fd);

  EXPECT_EQ(-1, fd);
  // The removal's error, which says why the name couldn't be replaced, not
  // the create's EEXIST.
  EXPECT_NE(EEXIST, err) << strerror(err);
  EXPECT_TRUE(fs::is_directory(name));
}

#ifdef PLATFORM_IS_POSIX_BASED
TEST_F(CreateFileTest, UsesTheGivenPermissions)
{
  fs::path name = dir / "out";
  mode_t mask = umask(0);
  umask(mask);

  int fd = ponyint_create_file_fd(name.string().c_str(), 0600,
    PONY_CREATE_BINARY);
  ASSERT_NE(-1, fd) << strerror(errno);
  close(fd);

  struct stat st;
  ASSERT_EQ(0, stat(name.string().c_str(), &st));
  EXPECT_EQ(0600 & ~mask, st.st_mode & 0777);
}
#endif

#ifdef PLATFORM_IS_POSIX_BASED
// With the directory read-only, the symlink at the name can't be removed. The
// open must then fail rather than follow it or write through it.
TEST_F(CreateFileTest, RefusesASymlinkItCannotRemove)
{
  if(geteuid() == 0)
    GTEST_SKIP() << "root ignores the directory's permissions";

  fs::path victim = dir / "victim";
  fs::path sub = dir / "sub";
  fs::path name = sub / "out";
  write_text(victim, "ORIGINAL");
  ASSERT_TRUE(fs::create_directory(sub));
  fs::create_symlink(victim, name);
  ASSERT_EQ(0, chmod(sub.string().c_str(), 0555));

  int fd = ponyint_create_file_fd(name.string().c_str(), 0666,
    PONY_CREATE_BINARY);
  int err = errno;

  if(fd != -1)
  {
    // A write the victim would show if the open followed the link.
    (void)!write(fd, "MARKER", 6);
    close(fd);
  }

  chmod(sub.string().c_str(), 0755);

  EXPECT_EQ(-1, fd);
  EXPECT_EQ(EACCES, err) << strerror(err);
  EXPECT_EQ("ORIGINAL", read_text(victim));
  EXPECT_TRUE(fs::is_symlink(fs::symlink_status(name)));
}
#endif

TEST_F(CreateFileTest, CreatesDirectory)
{
  fs::path path = dir / "new";
  EXPECT_TRUE(ponyint_create_dir(path.string().c_str()));
  EXPECT_TRUE(fs::is_directory(path));
}

TEST_F(CreateFileTest, KeepsDirectoryAndItsFiles)
{
  fs::path path = dir / "old";
  ASSERT_TRUE(fs::create_directory(path));
  write_text(path / "file", "text");

  EXPECT_TRUE(ponyint_create_dir(path.string().c_str()));
  EXPECT_EQ("text", read_text(path / "file"));
}

TEST_F(CreateFileTest, ReplacesFileWithDirectory)
{
  fs::path path = dir / "file";
  write_text(path, "text");

  EXPECT_TRUE(ponyint_create_dir(path.string().c_str()));
  EXPECT_TRUE(fs::is_directory(path));
}

#ifdef PLATFORM_IS_POSIX_BASED
// Both / and /usr usually belong to root, and the user of the tests usually
// isn't root. The sandbox of a Nix build has no /usr.
TEST_F(CreateFileTest, KeepsDirectoryOfTheOwnerOfItsParent)
{
  struct stat root;
  struct stat usr;
  ASSERT_EQ(0, stat("/", &root));

  if((lstat("/usr", &usr) != 0) || (geteuid() == usr.st_uid) ||
    (root.st_uid != usr.st_uid) || !S_ISDIR(usr.st_mode))
    GTEST_SKIP() << "/usr isn't a directory of another user who has / too";

  EXPECT_TRUE(ponyint_create_dir("/usr"));
}

TEST_F(CreateFileTest, RejectsDirectoryOfAnotherUser)
{
  if(geteuid() != 0)
    GTEST_SKIP() << "only root can give a directory to another user";

  fs::path path = dir / "theirs";
  ASSERT_TRUE(fs::create_directory(path));
  ASSERT_EQ(0, chown(path.string().c_str(), 1, (gid_t)-1));

  errno = 0;
  EXPECT_FALSE(ponyint_create_dir(path.string().c_str()));
  EXPECT_EQ(EEXIST, errno);
  EXPECT_TRUE(fs::is_directory(path));

  // The same directory is fine if that user has the parent too.
  ASSERT_EQ(0, chown(dir.string().c_str(), 1, (gid_t)-1));
  EXPECT_TRUE(ponyint_create_dir(path.string().c_str()));
}
#endif

TEST_F(CreateFileTest, DirectoryWithoutParentFails)
{
  fs::path path = dir / "missing" / "new";
  errno = 0;
  EXPECT_FALSE(ponyint_create_dir(path.string().c_str()));
  EXPECT_EQ(ENOENT, errno);
}
