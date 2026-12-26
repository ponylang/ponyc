#include <gtest/gtest.h>
#include <platform.h>

#include <stdio.h>
#include <string>

extern "C"
{
PONY_API void pony_os_std_write(FILE* fp, char* buffer, size_t len);
PONY_API void pony_os_std_flush(FILE* fp);
}

// An escape sequence means something to a terminal only. A file gets it as it
// is.
TEST(StdFd, WriteKeepsEscapeSequencesInAFile)
{
  const char bytes[] = "A\x1b[31mB\x1b[2J\x1b[H\0\x1b[5;7mC\x1b[";
  const std::string data(bytes, sizeof(bytes) - 1);

  FILE* file = tmpfile();
  ASSERT_NE(nullptr, file);
  std::string buffer = data;
  pony_os_std_write(file, &buffer[0], buffer.size());
  pony_os_std_write(file, &buffer[0], 0);
  pony_os_std_flush(file);
  rewind(file);

  char read[64];
  size_t count = fread(read, 1, sizeof(read), file);
  fclose(file);
  EXPECT_EQ(data, std::string(read, count));
}
