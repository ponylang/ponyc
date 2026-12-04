#ifndef TEST_LIBPONYRT_GC_TEST_SECTIONS_H
#define TEST_LIBPONYRT_GC_TEST_SECTIONS_H

#include <gtest/gtest.h>

// Skips a test that needs the descriptor and constant sections when the build
// linked the test binary without ponyc's linker script, because the linker
// can't use it (test/libponyrt/CMakeLists.txt). In every other build, the test
// runs and checks the sections.
#ifdef PONY_TESTS_WITHOUT_SECTIONS_SCRIPT
#  define SKIP_WITHOUT_SECTIONS() \
     GTEST_SKIP() << "linked without ponyc's linker script"
#else
#  define SKIP_WITHOUT_SECTIONS() ((void)0)
#endif

#endif
