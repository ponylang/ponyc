#ifndef UNIT_UTIL_H
#define UNIT_UTIL_H

#include <gtest/gtest.h>
#include <platform.h>

#include <initializer_list>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include <ast/ast.h>
#include <pass/pass.h>
#include <codegen/codegen.h>

// Provide a short alias for ASSERT_NO_FATAL_FAILURE
#define DO(...) ASSERT_NO_FATAL_FAILURE(__VA_ARGS__)

// Assert that the given node exists and is the specified id
#define ASSERT_ID(expected, ast) \
  { \
    ast_t* t = (ast); \
    ASSERT_NE((void*)NULL, t); \
    ASSERT_EQ(expected, ast_id(t)); \
  }

#ifdef PLATFORM_IS_VISUAL_STUDIO
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

extern "C" {
void Main_runtime_override_defaults_oo(void* opt);
}

/// Creates a directory with a name that starts with `prefix`, and returns its
/// path. No other test has it, also not one in another process.
std::string make_test_dir(const std::string& prefix);

class PassTest : public testing::Test
{
protected:
  pass_opt_t opt;
  ast_t* program; // AST produced from given source
  ast_t* module;  // AST of first module, cache of ast_child(program)
  ast_t* file;    // AST of first file in first module
  compile_t* compile;
  pass_id last_pass;

  virtual void SetUp();
  virtual void TearDown();

  // Override the default builtin source. If NULL, the real builtin module is
  // used
  void set_builtin(const char* src);

  // Adds SourceLoc, the type of `__loc`, to the default builtin source. Use
  // this for a test that needs nothing else from the real builtin module,
  // which takes much longer to compile.
  void add_source_loc_to_builtin();

  // The builtin package source the tests use by default.
  static const char* default_builtin();

  // The default builtin package with `methods` added to Array, and `types`
  // after the other types. They can use @cb.
  static std::string builtin_with_array_methods(const std::string& methods,
    const std::string& types = "");

  // Add an additional module source
  void add_module(const char* path, const char* src);

  // Add an additional module backed by a real filesystem directory
  void add_module_path(const char* path, const char* real_dir);

  // Override the default path of the main module (useful for module loops)
  void default_module_name(const char* path);

  // Count the number of symbol table references to the specified name in all
  // symbol tables in the given tree
  size_t ref_count(ast_t* ast, const char* name);

  // Check that the 2 given chunks of AST are the same. Siblings of the ASTs
  // are ignored.
  // Errors are checked with ASSERTs, call in ASSERT_NO_FATAL_FAILURE.
  // With generated_create, a constructor called `create` in `expect` can have a
  // generated name in `actual`, as in a type that the program didn't write.
  void check_ast_same(ast_t* expect, ast_t* actual,
    bool generated_create = false);


  // Test methods.
  // These all build the given src code, up to the specified pass, and check
  // the resulting tree as required.
  // On successful build the resulting AST is stored in the program member with
  // the module and file members pointing to the appropriate nodes.
  // These methods all use ASSERTs, call in ASSERT_NO_FATAL_FAILURE.

  // Check that the given source compiles to the specified pass without error
  void test_compile(const char* src, const char* pass);

  // Compile the given source to the specified pass, and accept an error. After
  // an error, the program member is NULL. The module and file members are
  // always NULL.
  void test_compile_or_error(const char* src, const char* pass);

  // Check that the given source compiles to the specified pass without error.
  // Starts from an AST built in a previous call to test_compile
  void test_compile_resume(const char* src);

  // Check that resuming the compile of the AST built in a previous call to
  // test_compile, to the specified pass, fails with the given errors, as
  // test_expected_errors checks them.
  void test_expected_errors_resume(const char* pass, const char** errors);

  // Check that the given source fails when compiled to the specified pass
  void test_error(const char* src, const char* pass);

  // Check that the given source fails when compiled to the specified pass,
  // that a specific number of errors are produced, and that the errors match
  // expected text, given as a NULL-terminated array of NULL-terminated strings.
  void test_expected_errors(const char* src, const char* pass,
    const char** errors);

  // Performs the same check as test_expected_errors, and alse checks all
  // errors within each error frame, given as a NULL-terminated array of
  // NULL-terminated arrays of additional error messages.
  void test_expected_error_frames(const char* src, const char* pass,
    const char** errors, const char*** frames);

  // Check that the given source fails at the given pass with the single
  // given error, and that one of that error's frames contains the given text.
  void test_expected_error_with_frame(const char* src, const char* pass,
    const char* error, const char* frame);

  // Checks that the stored errors match the NULL-terminated expected
  // substrings.
  void check_expected_errors(const char** expected_errors);

  // Checks the position of the error at `index` in the list.
  void check_error_at(size_t index, size_t line, size_t pos);

  // Checks the position of the error at `index` in the list, and the text and
  // position of its first Info line.
  void check_error_info(size_t index, size_t line, size_t pos,
    const char* info, size_t info_line, size_t info_pos);

  // Checks that the list has an error and that every error has the text
  // `msg`.
  void check_every_error(const char* msg);

  // Whether the first error has an Info line with the text `info`.
  bool has_info(const char* info);

  // Checks that the first error has an Info line with the text `info` at the
  // given position.
  void check_info_at(const char* info, size_t line, size_t pos);

  // Checks that the error at `index` in the list has an Info line with the
  // text `info` at the given position.
  void check_info_at(size_t index, const char* info, size_t line, size_t pos);

  // Checks the text and position of the Info line at `n` (from 0) of the error
  // at `index` in the list.
  void check_nth_info(size_t index, size_t n, const char* info, size_t line,
    size_t pos);

  // Checks the number of Info lines of the error at `index` in the list.
  void check_info_count(size_t index, size_t count);

  // Checks the line of the error at `index` in the list.
  void check_error_line(size_t index, size_t line);

  // Checks the line and source text substring of the error at `index`.
  void check_error_source(size_t index, size_t line, const char* source_sub);

  // Checks that the error at `index` has an Info line matching `info` exactly.
  void check_frame_exact(size_t index, const char* info);

  // Checks that the error at `index` has an Info line containing `needle`.
  void check_frame_contains(size_t index, const char* needle);

  // Checks that the error at `index` has an Info line matching `info` at
  // `line` (and containing `source_sub` in its source text when non-NULL).
  void check_frame_at_line(size_t index, size_t line, const char* info,
    const char* source_sub = NULL);

  // Checks that no Info line of the error at `index` contains `needle`.
  void check_no_frame_contains(size_t index, const char* needle);

  // Checks that the errors are for the unassigned locals in `names`, one
  // letter each, in that order, on successive lines from `line`.
  void check_unassigned_order(const char* names, size_t line);

  // Check that the 2 given sources compile to give the same AST for the first
  // module
  void test_equiv(const char* actual_src, const char* actual_pass,
    const char* expect_src, const char* expect_pass);


  // Find the type of the parameter, field or local variable with the specified
  // name in the previously built program.
  // If there are multiple matches the first found will be returned.
  // Returns: type of specified name, NULL if none found.
  ast_t* type_of(const char* name);

  // A union or intersection type (`id`) of the types of the named parameters,
  // fields or local variables in the previously built program. The compiler's
  // passes never see this type, so its members can include types that a
  // program can't write in a union or intersection, such as a struct.
  // TearDown frees the type.
  ast_t* typeexpr_of(token_id id, std::initializer_list<const char*> names);

  // Lookup the specified name in the symbol table of the given AST node,
  // without checking any symbol tables of outer scopes.
  // Returns: the AST found in the symbol table, NULL if not found.
  ast_t* lookup_in(ast_t* ast, const char* name);

  // Lookup the type with the given name in the previously loaded module.
  // Returns: the AST of the type definition, NULL if not found.
  ast_t* lookup_type(const char* name);

  // Lookup the member with the given name in the type with the given name in
  // the previously loaded module.
  // Returns: the AST of the named definition, NULL if not found.
  ast_t* lookup_member(const char* type_name, const char* member_name);

  // Lookup the first instance of the given integer as a number literal in
  // the previously loaded module
  ast_t* numeric_literal(uint64_t num);

  // The error at `index` in the list, or NULL.
  errormsg_t* nth_error(size_t index);

  // The first Info line with the text `info` of the error at `index` in the
  // list, or NULL.
  errormsg_t* find_info(size_t index, const char* info);

private:
  const char* _builtin_src;
  std::string _extended_builtin;
  const char* _first_pkg_path;
  std::vector<ast_t*> _typeexprs;

  // Attempt to compile the module with the specified name into a program.
  // Errors are checked with ASSERTs, call in ASSERT_NO_FATAL_FAILURE.
  void build_module(const char* pass, const char* src,
    const char* module_name, bool check_good, const char** expected_errors,
    bool resume);

  // Find the type of the parameter, field or local variable with the specified
  // name in the given AST.
  // If there are multiple matches the first found will be returned.
  // Returns: type of specified name, NULL if none found.
  ast_t* type_of_within(ast_t* ast, const char* name);

  ast_t* numeric_literal_within(ast_t* ast, uint64_t num);
};


// Give `arrow` a view context with a sibling that is always non-sendable, as
// an element of a tuple beside a `ref` has.
void force_downgrade(ast_t* arrow);


class Environment : public testing::Environment
{
private:
  virtual void SetUp();
  virtual void TearDown();
};


// TwoGuard has a method with an iftype guard. If two types both have a method
// that returns TwoGuard, comparing them has no finite check (see
// run_finite_check in subtype.c), so it can have no answer where a finite check
// would have one.
#define TWO_GUARD_TYPE \
  "interface TwoGuard\n" \
  "  fun guarded[TG: Any val](): (U8 | None)\n" \
  "  fun guarded[TG: Any val](): U8 iftype TG <: U8\n"
#define TWO_GUARD_IN_INTERFACE "  fun guard(): TwoGuard\n"
#define TWO_GUARD_IN_CLASS "  fun guard(): TwoGuard => guard()\n"


// Two and Three are one type at run time, and Mid is the same type too. The
// type checker takes too many steps to compare Two with Three, so a program
// that has a G[Two], a G[Mid] and a G[Three] takes the fallback (gentrace.c,
// takes_fallback). Without the iftype guard, there would be an answer.
extern const char* const uncompared_types;


// `count` classes K0, K1... and interfaces J0, J1... The check of K0 against J0
// compares each class with each interface.
std::string ring_of_types(int count);

// Shuffles the n items at `items` with `rng`. The standard leaves the
// algorithm of std::shuffle and of the standard distributions to each
// library, but fixes mt19937's output, so this shuffle, which uses only that
// output, gives one order with every standard library.
template <typename T>
static void seeded_shuffle(T* items, size_t n, std::mt19937* rng)
{
  for(size_t i = n; i > 1; i--)
    std::swap(items[i - 1], items[(*rng)() % i]);
}

#endif
