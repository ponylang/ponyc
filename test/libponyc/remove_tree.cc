#include <gtest/gtest.h>
#include <platform.h>

#ifdef PLATFORM_IS_POSIX_BASED

#include "remove_tree.h"

#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <string>
#include <system_error>

class RemoveTreeTest: public testing::Test
{
protected:
  std::string tmpdir;

  virtual void SetUp()
  {
    const char* temporary = getenv("TMPDIR");
    if(temporary == NULL || temporary[0] == '\0')
      temporary = "/tmp";

    std::string pattern = std::string(temporary) + "/remove_tree_test_XXXXXX";
    char* result = mkdtemp(&pattern[0]);
    ASSERT_NE(result, (char*)NULL);
    tmpdir = pattern;
  }

  virtual void TearDown()
  {
    if(!tmpdir.empty())
    {
      std::error_code ec;
      std::filesystem::remove_all(tmpdir, ec);
    }
  }

  std::string path(const char* name)
  {
    return tmpdir + "/" + name;
  }

  static bool exists(const std::string& p)
  {
    struct stat st;
    return lstat(p.c_str(), &st) == 0;
  }

  static void make_file(const std::string& p)
  {
    int fd = open(p.c_str(), O_CREAT | O_WRONLY, 0644);
    ASSERT_GE(fd, 0);
    close(fd);
  }

  // Make a chain of depth nested directories under the directory at p.
  static void make_chain(const std::string& p, size_t depth)
  {
    int fd = open(p.c_str(), O_RDONLY | O_DIRECTORY);
    ASSERT_GE(fd, 0);

    for(size_t i = 0; i < depth; i++)
    {
      ASSERT_EQ(mkdirat(fd, "d", 0755), 0);
      int next = openat(fd, "d", O_RDONLY | O_DIRECTORY);
      close(fd);
      ASSERT_GE(next, 0);
      fd = next;
    }

    close(fd);
  }

  void make_victim()
  {
    ASSERT_EQ(mkdir(path("victim").c_str(), 0755), 0);
    make_file(path("victim/precious"));
  }
};

TEST_F(RemoveTreeTest, MissingPathIsANoOp)
{
  pony_remove_tree(path("missing").c_str());
  ASSERT_TRUE(exists(tmpdir));
}

TEST_F(RemoveTreeTest, RegularFileAtTopIsRemoved)
{
  make_file(path("file"));
  pony_remove_tree(path("file").c_str());
  ASSERT_FALSE(exists(path("file")));
}

TEST_F(RemoveTreeTest, SymlinkAtTopIsRemovedAsALink)
{
  make_victim();
  ASSERT_EQ(symlink(path("victim").c_str(), path("link").c_str()), 0);

  pony_remove_tree(path("link").c_str());

  ASSERT_FALSE(exists(path("link")));
  ASSERT_TRUE(exists(path("victim/precious")));
}

TEST_F(RemoveTreeTest, SymlinkInTreeIsRemovedAsALink)
{
  make_victim();
  ASSERT_EQ(mkdir(path("tree").c_str(), 0755), 0);
  ASSERT_EQ(symlink(path("victim").c_str(), path("tree/link").c_str()), 0);

  pony_remove_tree(path("tree").c_str());

  ASSERT_FALSE(exists(path("tree")));
  ASSERT_TRUE(exists(path("victim/precious")));
}

// The system follows a symlink whose name ends in a slash, so such a path
// must not be removed.
TEST_F(RemoveTreeTest, PathEndingInSlashIsNotRemoved)
{
  make_victim();
  ASSERT_EQ(symlink(path("victim").c_str(), path("link").c_str()), 0);

  pony_remove_tree((path("link") + "/").c_str());

  ASSERT_TRUE(exists(path("link")));
  ASSERT_TRUE(exists(path("victim/precious")));
}

// On Linux, opening a FIFO with O_DIRECTORY fails before the open can block,
// so there this test can't tell whether O_NONBLOCK is set.
TEST_F(RemoveTreeTest, FifosAreRemoved)
{
  ASSERT_EQ(mkdir(path("tree").c_str(), 0755), 0);
  ASSERT_EQ(mkfifo(path("tree/fifo").c_str(), 0644), 0);
  ASSERT_EQ(mkfifo(path("fifo").c_str(), 0644), 0);

  pony_remove_tree(path("tree").c_str());
  pony_remove_tree(path("fifo").c_str());

  ASSERT_FALSE(exists(path("tree")));
  ASSERT_FALSE(exists(path("fifo")));
}

// The full path of the deepest entry is longer than PATH_MAX. Long names keep
// the tree shallow, so the walk needs few open directories.
TEST_F(RemoveTreeTest, TreeLongerThanPathMaxIsRemoved)
{
  const std::string name(200, 'd');
  const size_t depth = (PATH_MAX / (name.size() + 1)) + 2;

  ASSERT_EQ(mkdir(path("tree").c_str(), 0755), 0);
  int fd = open(path("tree").c_str(), O_RDONLY | O_DIRECTORY);
  ASSERT_GE(fd, 0);

  for(size_t i = 0; i < depth; i++)
  {
    ASSERT_EQ(mkdirat(fd, name.c_str(), 0755), 0);
    int next = openat(fd, name.c_str(), O_RDONLY | O_DIRECTORY);
    close(fd);
    ASSERT_GE(next, 0);
    fd = next;
  }

  int file = openat(fd, "f", O_CREAT | O_WRONLY, 0644);
  close(fd);
  ASSERT_GE(file, 0);
  close(file);

  pony_remove_tree(path("tree").c_str());
  ASSERT_FALSE(exists(path("tree")));
}

TEST_F(RemoveTreeTest, TreeJustWithinTheLimitIsRemoved)
{
  ASSERT_EQ(mkdir(path("tree").c_str(), 0755), 0);
  make_chain(path("tree"), PONY_REMOVE_TREE_MAX_DEPTH - 1);

  pony_remove_tree(path("tree").c_str());
  ASSERT_FALSE(exists(path("tree")));
}

TEST_F(RemoveTreeTest, TreeAtTheLimitIsLeftInPlace)
{
  ASSERT_EQ(mkdir(path("tree").c_str(), 0755), 0);
  make_chain(path("tree"), PONY_REMOVE_TREE_MAX_DEPTH);

  pony_remove_tree(path("tree").c_str());
  ASSERT_TRUE(exists(path("tree")));
}

#endif
