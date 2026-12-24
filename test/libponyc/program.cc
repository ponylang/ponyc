#include <gtest/gtest.h>
#include <platform.h>
#include <ast/ast.h>
#include <ast/symtab.h>
#include <pkg/program.h>
#include <pkg/package.h>

#ifdef PLATFORM_IS_POSIX_BASED
#include <ast/stringtab.h>
#include <codegen/genopt.h>
#include <llvm-c/Core.h>
#include <llvm-c/TargetMachine.h>
#include <sys/stat.h>
#include <cstdlib>
#include <cstring>
#include <string>
#endif


class ProgramTest : public testing::Test
{};


TEST(ProgramTest, PackageID)
{
  ast_t* prog = ast_blank(TK_PROGRAM);
  ASSERT_NE((void*)NULL, prog);

  ASSERT_EQ((unsigned int)0, program_assign_module_id(prog));
  ASSERT_EQ((unsigned int)1, program_assign_module_id(prog));
  ASSERT_EQ((unsigned int)2, program_assign_module_id(prog));
  ASSERT_EQ((unsigned int)3, program_assign_module_id(prog));
  ASSERT_EQ((unsigned int)4, program_assign_module_id(prog));
  ASSERT_EQ((unsigned int)5, program_assign_module_id(prog));

  ast_free(prog);
}


TEST(ProgramTest, MethodSources)
{
  ast_t* prog = ast_blank(TK_PROGRAM);
  ast_t* method = ast_blank(TK_FUN);
  ast_t* entry = ast_blank(TK_NOMINAL);
  ast_t* first = ast_blank(TK_FUN);
  ast_t* second = ast_blank(TK_FUN);

  ASSERT_EQ((void*)NULL, program_method_sources(prog, method));

  program_set_method_source(prog, method, entry, first, false);
  program_add_method_source(prog, method, entry, second, true);
  method_source_t* s = program_method_sources(prog, method);
  ASSERT_NE((void*)NULL, s);
  ASSERT_EQ(entry, s->entry);
  ASSERT_EQ(first, s->member);
  ASSERT_FALSE(s->body);
  ASSERT_NE((void*)NULL, s->next);
  ASSERT_EQ(second, s->next->member);
  ASSERT_TRUE(s->next->body);
  ASSERT_EQ((void*)NULL, s->next->next);

  // Setting a source replaces both.
  program_set_method_source(prog, method, entry, second, false);
  s = program_method_sources(prog, method);
  ASSERT_NE((void*)NULL, s);
  ASSERT_EQ(second, s->member);
  ASSERT_FALSE(s->body);
  ASSERT_EQ((void*)NULL, s->next);

  program_remove_method_sources(prog, method);
  ASSERT_EQ((void*)NULL, program_method_sources(prog, method));

  ast_free(second);
  ast_free(first);
  ast_free(entry);
  ast_free(method);
  ast_free(prog);
}


TEST(ProgramTest, NoLibs)
{
  ast_t* prog = ast_blank(TK_PROGRAM);
  ASSERT_NE((void*)NULL, prog);

  pass_opt_t opt;
  pass_opt_init(&opt);

  program_lib_build_args(prog, &opt, "", "", "pre", "post", "", "");

  ASSERT_EQ(errors_get_count(opt.check.errors), 0);
  errors_print(opt.check.errors);
  pass_opt_done(&opt);
  ASSERT_STREQ("prepost", program_lib_args(prog));

  ast_free(prog);
}


TEST(ProgramTest, OneLib)
{
  ast_t* prog = ast_blank(TK_PROGRAM);
  ASSERT_NE((void*)NULL, prog);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(use_library(prog, "foo", NULL, &opt));

  program_lib_build_args(prog, &opt, "", "", "", "", "", "");

  ASSERT_EQ(errors_get_count(opt.check.errors), 0);
  errors_print(opt.check.errors);
  pass_opt_done(&opt);

  const char* expect = "\"foo\" ";
  ASSERT_STREQ(expect, program_lib_args(prog));

  ast_free(prog);
}


TEST(ProgramTest, OneLibWithAmbles)
{
  ast_t* prog = ast_blank(TK_PROGRAM);
  ASSERT_NE((void*)NULL, prog);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(use_library(prog, "foo", NULL, &opt));

  program_lib_build_args(prog, &opt, "", "", "pre", "post", "lpre", "lpost");

  ASSERT_EQ(errors_get_count(opt.check.errors), 0);
  errors_print(opt.check.errors);
  pass_opt_done(&opt);

  const char* expect = "prelpre\"foo\"lpost post";
  ASSERT_STREQ(expect, program_lib_args(prog));

  ast_free(prog);
}


TEST(ProgramTest, MultipleLibs)
{
  ast_t* prog = ast_blank(TK_PROGRAM);
  ASSERT_NE((void*)NULL, prog);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(use_library(prog, "foo", NULL, &opt));
  ASSERT_TRUE(use_library(prog, "bar", NULL, &opt));
  ASSERT_TRUE(use_library(prog, "wombat", NULL, &opt));

  program_lib_build_args(prog, &opt, "", "", "", "", "", "");

  ASSERT_EQ(errors_get_count(opt.check.errors), 0);
  errors_print(opt.check.errors);
  pass_opt_done(&opt);

  const char* expect = "\"foo\" \"bar\" \"wombat\" ";
  ASSERT_STREQ(expect, program_lib_args(prog));

  ast_free(prog);
}


TEST(ProgramTest, MultipleLibsWithAmbles)
{
  ast_t* prog = ast_blank(TK_PROGRAM);
  ASSERT_NE((void*)NULL, prog);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(use_library(prog, "foo", NULL, &opt));
  ASSERT_TRUE(use_library(prog, "bar", NULL, &opt));
  ASSERT_TRUE(use_library(prog, "wombat", NULL, &opt));

  program_lib_build_args(prog, &opt, "", "", "pre", "post", "lpre", "lpost");

  ASSERT_EQ(errors_get_count(opt.check.errors), 0);
  errors_print(opt.check.errors);
  pass_opt_done(&opt);

  const char* expect =
    "prelpre\"foo\"lpost lpre\"bar\"lpost lpre\"wombat\"lpost post";

  ASSERT_STREQ(expect, program_lib_args(prog));

  ast_free(prog);
}


TEST(ProgramTest, RepeatedLibs)
{
  ast_t* prog = ast_blank(TK_PROGRAM);
  ASSERT_NE((void*)NULL, prog);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(use_library(prog, "foo", NULL, &opt));
  ASSERT_TRUE(use_library(prog, "bar", NULL, &opt));
  ASSERT_TRUE(use_library(prog, "bar", NULL, &opt));
  ASSERT_TRUE(use_library(prog, "foo", NULL, &opt));
  ASSERT_TRUE(use_library(prog, "wombat", NULL, &opt));

  program_lib_build_args(prog, &opt, "", "", "" "", "", "", "");

  ASSERT_EQ(errors_get_count(opt.check.errors), 0);
  errors_print(opt.check.errors);
  pass_opt_done(&opt);

  const char* expect = "\"foo\" \"bar\" \"wombat\" ";
  ASSERT_STREQ(expect, program_lib_args(prog));

  ast_free(prog);
}


TEST(ProgramTest, BadLibName)
{
  ast_t* prog = ast_blank(TK_PROGRAM);
  ASSERT_NE((void*)NULL, prog);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_FALSE(use_library(prog, "foo\nbar", NULL, &opt));
  ASSERT_FALSE(use_library(prog, "foo\tbar", NULL, &opt));
  ASSERT_FALSE(use_library(prog, "foo;bar", NULL, &opt));
  ASSERT_FALSE(use_library(prog, "foo$bar", NULL, &opt));
  //ASSERT_FALSE(use_library(prog, "foo\\bar", NULL, &opt));

  ASSERT_EQ(errors_get_count(opt.check.errors), 4);
  pass_opt_done(&opt);

  ast_free(prog);
}


TEST(ProgramTest, LibPathsRelative)
{
  ast_t* prog = ast_blank(TK_PROGRAM);
  ASSERT_NE((void*)NULL, prog);
  ast_scope(prog);

  pass_opt_t opt;
  pass_opt_init(&opt);

  // create a fake module
  ast_t* pkg = create_module(prog, "/foo", "foo", &opt);
  ASSERT_NE((void*)NULL, pkg);

  // pretend we issue a use "path:..." from within that module
  ASSERT_TRUE(use_path(pkg, "bar", NULL, &opt));

  program_lib_build_args(prog, &opt, "static", "dynamic", "", "", "", "");

  ASSERT_EQ(errors_get_count(opt.check.errors), 0);
  errors_print(opt.check.errors);
  pass_opt_done(&opt);

  const char* expect = "static\"/foo/bar\" dynamic\"/foo/bar\" ";
  ASSERT_STREQ(expect, program_lib_args(prog));

  ast_free(prog);
}

TEST(ProgramTest, LibPathsAbsolute)
{
  ast_t* prog = ast_blank(TK_PROGRAM);
  ASSERT_NE((void*)NULL, prog);
  ast_scope(prog);

  pass_opt_t opt;
  pass_opt_init(&opt);

  // create a fake module
  ast_t* pkg = create_module(prog, "/foo", "foo", &opt);
  ASSERT_NE((void*)NULL, pkg);

  // pretend we issue a use "path:..." from within that module
  ASSERT_TRUE(use_path(pkg, "/bar", NULL, &opt));

  program_lib_build_args(prog, &opt, "static", "dynamic", "", "", "", "");

  ASSERT_EQ(errors_get_count(opt.check.errors), 0);
  errors_print(opt.check.errors);
  pass_opt_done(&opt);

  const char* expect = "static\"/bar\" dynamic\"/bar\" ";
  ASSERT_STREQ(expect, program_lib_args(prog));

  ast_free(prog);
}

#ifdef PLATFORM_IS_POSIX_BASED

extern const char* test_argv0;

namespace
{
  // A Linux triple of an architecture other than the build machine's, so a
  // build for it is a cross build on any host.
  char* cross_triple()
  {
    char* host = LLVMGetDefaultTargetTriple();
    bool host_is_aarch64 = (strncmp(host, "aarch64", 7) == 0)
      || (strncmp(host, "arm64", 5) == 0);
    LLVMDisposeMessage(host);
    return LLVMCreateMessage(host_is_aarch64
      ? "x86_64-unknown-linux-gnu" : "aarch64-unknown-linux-gnu");
  }

  struct LinkPaths
  {
    size_t count;
    bool user_dirs;
    bool os_dir;
  };

  bool has_lib_path(ast_t* prog, const char* path)
  {
    for(size_t i = 0; i < program_lib_path_count(prog); i++)
    {
      if(strcmp(program_lib_path_at(prog, i), path) == 0)
        return true;
    }
    return false;
  }

  // The lib paths that the link gets for a program with no libraries, when
  // the search paths hold two user directories with os_dir between them.
  // os_dir_from_os records os_dir in os_search_paths.
  LinkPaths link_paths(char* triple, const char* os_dir, bool os_dir_from_os,
    const char* sysroot = NULL)
  {
    ast_t* prog = ast_blank(TK_PROGRAM);
    pass_opt_t opt;
    pass_opt_init(&opt);
    opt.triple = triple;
    opt.sysroot = const_cast<char*>(sysroot);

    const char* user1 = stringtab(opt.strtab, "/ponyc-test/user1");
    const char* user2 = stringtab(opt.strtab, "/ponyc-test/user2");
    const char* os = stringtab(opt.strtab, os_dir);
    opt.module_search_paths = strlist_append(NULL, user1);
    opt.module_search_paths = strlist_append(opt.module_search_paths, os);
    opt.module_search_paths = strlist_append(opt.module_search_paths, user2);

    if(os_dir_from_os)
      opt.os_search_paths = strlist_append(NULL, os);

    program_lib_build_args_embedded(prog, &opt);
    LinkPaths result = {program_lib_path_count(prog),
      has_lib_path(prog, user1) && has_lib_path(prog, user2),
      has_lib_path(prog, os)};

    strlist_free(opt.module_search_paths);
    strlist_free(opt.os_search_paths);
    opt.module_search_paths = NULL;
    opt.os_search_paths = NULL;
    opt.triple = NULL;
    pass_opt_done(&opt);
    ast_free(prog);
    return result;
  }

  // Restores PONYPATH on every exit path, and starts with it unset.
  struct PonyPath
  {
    bool had = getenv("PONYPATH") != NULL;
    std::string value = had ? getenv("PONYPATH") : "";
    PonyPath() { unsetenv("PONYPATH"); }
    ~PonyPath()
    {
      if(had)
        setenv("PONYPATH", value.c_str(), 1);
      else
        unsetenv("PONYPATH");
    }
  };
}

// A cross build leaves out the search paths the host OS added, since they
// hold the build machine's libraries, and keeps the ones the user listed. A
// native build keeps both, unless it has a --sysroot that isn't a macOS SDK.
TEST(ProgramTest, CrossLinkLeavesOutOsSearchPaths)
{
  const char* os_dir = "/ponyc-test/os";
  char* cross = cross_triple();
  char* native = LLVMGetDefaultTargetTriple();

  LinkPaths cross_paths = link_paths(cross, os_dir, true);
  EXPECT_EQ(cross_paths.count, 2u);
  EXPECT_TRUE(cross_paths.user_dirs);
  EXPECT_FALSE(cross_paths.os_dir);

  LinkPaths native_paths = link_paths(native, os_dir, true);
  EXPECT_EQ(native_paths.count, 3u);
  EXPECT_TRUE(native_paths.user_dirs);
  EXPECT_TRUE(native_paths.os_dir);

  // With --sysroot, a native build doesn't link against the build machine's
  // libraries either. On macOS, --sysroot names an SDK, so it still does.
  LinkPaths sysroot_paths = link_paths(native, os_dir, true, "/ponyc-test");
  EXPECT_TRUE(sysroot_paths.user_dirs);
  EXPECT_EQ(sysroot_paths.os_dir, target_is_macosx(native));

  // The user listed the directory too, so module_init didn't record it.
  LinkPaths listed_paths = link_paths(cross, os_dir, false);
  EXPECT_EQ(listed_paths.count, 3u);
  EXPECT_TRUE(listed_paths.user_dirs);
  EXPECT_TRUE(listed_paths.os_dir);

  LLVMDisposeMessage(cross);
  LLVMDisposeMessage(native);
}

// module_init records an OS directory in os_search_paths only when it added
// the directory itself, not when the user already listed it with --path or
// PONYPATH. It records nothing else.
TEST(ProgramTest, ModuleInitRecordsOnlyOsAddedPaths)
{
  struct stat st;
  if((stat("/usr/local/lib", &st) != 0) || !S_ISDIR(st.st_mode))
    GTEST_SKIP() << "/usr/local/lib isn't a directory on this host";

  enum Listing { NOT_LISTED, BY_PATH, BY_PONYPATH };
  for(Listing listing : {NOT_LISTED, BY_PATH, BY_PONYPATH})
  {
    PonyPath ponypath;
    pass_opt_t opt;
    pass_opt_init(&opt);
    opt.argv0 = test_argv0;

    const char* dir = stringtab(opt.strtab, "/usr/local/lib");
    if(listing == BY_PATH)
      opt.module_search_paths = strlist_append(NULL, dir);
    else if(listing == BY_PONYPATH)
      setenv("PONYPATH", "/usr/local/lib", 1);

    ASSERT_TRUE(module_init(&opt)) << listing;

    EXPECT_NE(strlist_find(opt.module_search_paths, dir), nullptr) << listing;
    if(listing == NOT_LISTED)
      EXPECT_NE(strlist_find(opt.os_search_paths, dir), nullptr) << listing;
    else
      EXPECT_EQ(strlist_find(opt.os_search_paths, dir), nullptr) << listing;

    // Only directories the host OS supplies are recorded.
    for(strlist_t* p = opt.os_search_paths; p != NULL; p = strlist_next(p))
    {
      const char* path = strlist_data(p);
      EXPECT_TRUE((strcmp(path, "/usr/local/lib") == 0)
        || (strcmp(path, "/opt/local/lib") == 0)
        || (strcmp(path, "/usr/local/cxx_atomics") == 0)) << path;
    }

    module_done(&opt);
    pass_opt_done(&opt);
  }
}

#endif
