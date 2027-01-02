#include <gtest/gtest.h>
#include <platform.h>

#include <ponyc.h>
#include <ast/ast.h>
#include <ast/lexer.h>
#include <ast/source.h>
#include <ast/stringtab.h>
#include <pass/pass.h>
#include <pkg/package.h>
#include <type/subtype.h>
#include <type/subtype_cache.h>
#include <type/typealias.h>
#include <../libponyrt/pony.h>
#include <../libponyrt/mem/pool.h>
#include <ponyassert.h>

#include "util.h"
#include <string.h>
#include <filesystem>
#include <map>
#include <string>

// The number of errors in the list. errors_get_count also counts those that
// repeat an error in another copy of the same code.
static size_t stored_errors(errors_t* errors)
{
  size_t count = 0;

  for(errormsg_t* e = errors_get_first(errors); e != NULL; e = e->next)
    count++;

  return count;
}


using std::string;


string make_test_dir(const string& prefix)
{
  for(int i = 0; ; i++)
  {
    string dir = prefix + "_" + std::to_string(i);

    // False if it exists.
    if(std::filesystem::create_directory(dir))
      return dir;
  }
}


static const char* const _builtin =
  "primitive U8 is Real[U8]\n"
  "  new create(a: U8 = 0) => a\n"
  "  fun add(a: U8): U8 => this + a\n"
  "  fun mul(a: U8): U8 => this * a\n"
  "primitive I8 is Real[I8]"
  "  new create(a: I8 = 0) => a\n"
  "  fun neg(): I8 => -this\n"
  "  fun rem(a: I8): I8 => this % a\n"
  "primitive U16 is Real[U16]"
  "  new create(a: U16 = 0) => a\n"
  "primitive I16 is Real[I16]"
  "  new create(a: I16 = 0) => a\n"
  "  fun neg(): I16 => -this\n"
  "  fun mul(a: I16): I16 => this * a\n"
  "primitive U32 is Real[U32]"
  "  new create(a: U32 = 0) => a\n"
  "primitive I32 is Real[I32]"
  "  new create(a: I32 = 0) => a\n"
  "  fun neg(): I32 => -this\n"
  "  fun mul(a: I32): I32 => this * a\n"
  "primitive U64 is Real[U64]"
  "  new create(a: U64 = 0) => a\n"
  "  fun add(a: U64): U64 => this + a\n"
  "  fun sub(a: U64): U64 => this - a\n"
  "  fun mul(a: U64): U64 => this * a\n"
  "  fun div(a: U64): U64 => this / a\n"
  "  fun rem(a: U64): U64 => this % a\n"
  "  fun shl(a: U64): U64 => this << a\n"
  "  fun shr(a: U64): U64 => this >> a\n"
  "  fun add_unsafe(a: U64): U64 => this +~ a\n"
  "  fun sub_unsafe(a: U64): U64 => this -~ a\n"
  "  fun mul_unsafe(a: U64): U64 => this *~ a\n"
  "  fun div_unsafe(a: U64): U64 => this /~ a\n"
  "  fun rem_unsafe(a: U64): U64 => this %~ a\n"
  "  fun shl_unsafe(a: U64): U64 => this <<~ a\n"
  "  fun shr_unsafe(a: U64): U64 => this >>~ a\n"
  "  fun op_and(a: U64): U64 => this and a\n"
  "  fun op_or(a: U64): U64 => this or a\n"
  "  fun op_xor(a: U64): U64 => this xor a\n"
  "  fun op_not(): U64 => not this\n"
  "  fun eq(a: U64): Bool => this == a\n"
  "  fun ne(a: U64): Bool => this != a\n"
  "  fun lt(a: U64): Bool => this < a\n"
  "  fun le(a: U64): Bool => this <= a\n"
  "  fun ge(a: U64): Bool => this >= a\n"
  "  fun gt(a: U64): Bool => this > a\n"
  "primitive I64 is Real[I64]"
  "  new create(a: I64 = 0) => a\n"
  "  fun neg():I64 => -this\n"
  "  fun neg_unsafe(): I64 => -~this\n"
  "  fun add(a: I64): I64 => this + a\n"
  "  fun mul(a: I64): I64 => this * a\n"
  "  fun div(a: I64): I64 => this / a\n"
  "  fun rem(a: I64): I64 => this % a\n"
  "  fun eq(a: I64): Bool => this == a\n"
  "  fun op_or(a: I64): I64 => this or a\n"
  "  fun op_and(a: I64): I64 => this and a\n"
  "  fun op_xor(a: I64): I64 => this xor a\n"
  "primitive U128 is Real[U128]"
  "  new create(a: U128 = 0) => a\n"
  "  fun add(a: U128): U128 => this + a\n"
  "  fun mul(a: U128): U128 => this * a\n"
  "  fun div(a: U128): U128 => this / a\n"
  "  fun shl(a: U128): U128 => this << a\n"
  "primitive I128 is Real[I128]"
  "  new create(a: I128 = 0) => a\n"
  "  fun neg(): I128 => -this\n"
  "  fun add(a: I128): I128 => this + a\n"
  "  fun div(a: I128): I128 => this / a\n"
  "primitive ULong is Real[ULong]"
  "  new create(a: ULong = 0) => a\n"
  "primitive ILong is Real[ILong]"
  "  new create(a: ILong = 0) => a\n"
  "  fun neg(): ILong => -this\n"
  "primitive USize is Real[USize]"
  "  new create(a: USize = 0) => a\n"
  "  fun u64(): U64 => compile_intrinsic\n"
  "  fun op_xor(a: USize): USize => this xor a\n"
  "primitive ISize is Real[ISize]"
  "  new create(a: ISize = 0) => a\n"
  "  fun neg(): ISize => -this\n"
  "primitive F32 is Real[F32]"
  "  new create(a: F32 = 0) => a\n"
  "primitive F64 is Real[F64]"
  "  new create(a: F64 = 0) => a\n"
  "  fun add(a: F64): F64 => this + a\n"
  "  fun sub(a: F64): F64 => this - a\n"
  "  fun mul(a: F64): F64 => this * a\n"
  "  fun div(a: F64): F64 => this / a\n"
  "  fun neg(): F64 => -this\n"
  "  fun add_unsafe(a: F64): F64 => this +~ a\n"
  "  fun sub_unsafe(a: F64): F64 => this -~ a\n"
  "  fun mul_unsafe(a: F64): F64 => this *~ a\n"
  "  fun neg_unsafe(): F64 => -~this\n"
  "  fun eq(a: F64): Bool => this == a\n"
  "  fun lt(a: F64): Bool => this < a\n"
  "type Number is (Signed | Unsigned | Float)\n"
  "type Signed is (I8 | I16 | I32 | I64 | I128 | ILong | ISize)\n"
  "type Unsigned is (U8 | U16 | U32 | U64 | U128 | ULong | USize)\n"
  "type Float is (F32 | F64)\n"
  "trait val Real[A: Real[A] val]\n"
  "class val Env\n"
  "  new _create(argc: U32, argv: Pointer[Pointer[U8]] val,\n"
  "    envp: Pointer[Pointer[U8]] val)\n"
  "  => None\n"
  "primitive None\n"
  "trait val Eqable[A: Eqable[A] val]\n"
  "  fun eq(that: A): Bool => this is that\n"
  "  fun ne(that: A): Bool => not eq(that)\n"
  "interface tag Any\n"
  "interface Con\n"
  "  new tag create()\n"
  "interface tag _CapabilitySet\n"
  "primitive Bool\n"
  "  new create(a: Bool) => a\n"
  "  fun eq(a: Bool): Bool => this == a\n"
  "  fun op_and(a: Bool): Bool => this and a\n"
  "  fun op_or(a: Bool): Bool => this or a\n"
  "  fun op_xor(a: Bool): Bool => this xor a\n"
  "  fun op_not(): Bool => not this\n"
  "class val String\n"
  "  var _size: USize = 0\n"
  "  var _alloc: USize = 0\n"
  "  var _ptr: Pointer[U8] = Pointer[U8]\n"
  "struct Pointer[A]\n"
  "  new create() => compile_intrinsic\n"
  "  fun tag is_null(): Bool => compile_intrinsic\n"
  "primitive AsioEvent\n"
  "type AsioEventID is Pointer[AsioEvent] tag\n"
  "interface Seq[A]\n"
  "  fun apply(index: USize): this->A ?\n"
  // Fake up arrays (and iterators) enough to allow tests to
  // - create array literals
  // - call .values() iterator in a for loop
  // - be a subtype of Seq
  "class ArrayValues[A]\n"
  "  fun ref has_next(): Bool => false\n"
  "  fun ref next(): A ? => error\n"
  "class Array[A] is Seq[A]\n"
  "  var _size: USize = 0\n"
  "  var _alloc: USize = 0\n"
  "  var _ptr: Pointer[A] = Pointer[A]\n"
  "  new create(len: USize = 0) => true\n"
  "  fun ref push(value: A) => true\n"
  "  fun apply(index: USize): this->A ? => error\n"
  "  fun values(): Iterator[this->A]^ =>\n"
  "    ArrayValues[this->A]\n"
  "interface Iterator[A: #any*]\n"
  "  fun ref has_next(): Bool\n"
  "  fun ref next(): A ?\n"
  "primitive DoNotOptimise\n"
  "  fun apply[A](obj: A) => compile_intrinsic\n"
  "  fun observe() => compile_intrinsic\n"
  "struct NullablePointer[A]\n"
  "  new none() => compile_intrinsic\n"
  "  new create(that: A) => compile_intrinsic\n"
  "struct RuntimeOptions\n";

void Main_runtime_override_defaults_oo(void* opt)
{
  (void)opt;
  return;
}

// The hygienic id in the expected AST that each one in the actual AST stands
// for.
typedef std::map<std::string, std::string> hygienic_ids_t;

// Check whether the 2 given ASTs are identical
static bool compare_asts(ast_t* expected, ast_t* actual, hygienic_ids_t& ids,
  bool generated_create, errors_t *errors)
{
  pony_assert(expected != NULL);
  pony_assert(actual != NULL);

  token_id expected_id = ast_id(expected);
  token_id actual_id = ast_id(actual);

  if(expected_id != actual_id)
  {
    ast_error(errors, expected,
      "AST ID mismatch, got %d (%s), expected %d (%s)",
      ast_id(actual), ast_get_print(actual),
      ast_id(expected), ast_get_print(expected));
    return false;
  }

  // Even in 2 ASTS that we consider to be the same, hygienic ids might not
  // match each other. Each one in the actual AST has to stand for the same one
  // in the expected AST everywhere. The reverse doesn't hold: a test can write
  // an id that the compiler also gives to a package.
  if(ast_id(expected) == TK_ID && ast_name(actual)[0] == '$' &&
    ((ast_name(expected)[0] == '$') || (generated_create &&
    (strcmp(ast_name(expected), "create") == 0))))
  {
    const std::string& stands_for =
      ids.emplace(ast_name(actual), ast_name(expected)).first->second;

    if(stands_for != ast_name(expected))
    {
      ast_error(errors, expected, "AST hygienic id mismatch, got %s for %s",
        ast_name(actual), ast_name(expected));
      return false;
    }
  }
  else if(expected_id == TK_STRING)
  {
    // Use length-aware comparison for strings so embedded nulls are compared
    // correctly. strcmp would stop at the first null byte.
    size_t expected_len = ast_name_len(expected);
    size_t actual_len = ast_name_len(actual);
    if(expected_len != actual_len ||
      memcmp(ast_name(expected), ast_name(actual), expected_len) != 0)
    {
      ast_error(errors, expected, "AST string mismatch, got %s, expected %s",
        ast_get_print(actual), ast_get_print(expected));
      return false;
    }
  }
  else if(strcmp(ast_get_print(expected), ast_get_print(actual)) != 0)
  {
    ast_error(errors, expected, "AST text mismatch, got %s, expected %s",
      ast_get_print(actual), ast_get_print(expected));
    return false;
  }

  if(ast_has_scope(expected) && !ast_has_scope(actual))
  {
    ast_error(errors, expected, "AST missing scope");
    return false;
  }

  if(!ast_has_scope(expected) && ast_has_scope(actual))
  {
    ast_error(errors, actual, "Unexpected AST scope");
    return false;
  }

  // Check types
  ast_t* expected_type = ast_type(expected);
  ast_t* actual_type = ast_type(actual);

  if(expected_type != NULL || actual_type != NULL)
  {
    if(expected_type == NULL)
    {
      ast_error(errors, actual, "Unexpected type found, %s",
        ast_get_print(actual_type));
      return false;
    }

    if(actual_type == NULL)
    {
      ast_error(errors, actual, "Expected type not found, %s",
        ast_get_print(expected_type));
      return false;
    }

    if(!compare_asts(expected_type, actual_type, ids, generated_create,
      errors))
      return false;
  }

  // Check children
  ast_t* expected_child = ast_child(expected);
  ast_t* actual_child = ast_child(actual);

  while(expected_child != NULL && actual_child != NULL)
  {
    if(!compare_asts(expected_child, actual_child, ids, generated_create,
      errors))
      return false;

    expected_child = ast_sibling(expected_child);
    actual_child = ast_sibling(actual_child);
  }

  if(expected_child != NULL)
  {
    ast_error(errors, expected, "Expected child %s not found",
      ast_get_print(expected));
    return false;
  }

  if(actual_child != NULL)
  {
    ast_error(errors, actual, "Unexpected child node found, %s",
      ast_get_print(actual));
    return false;
  }

  return true;
}


// class PassTest

extern const char* test_argv0;

void PassTest::SetUp()
{
  // Reset thread-local subtype-cache state so tests can't inherit it
  // from one another. The cache is otherwise cleared when a
  // subtype check starts, but a test that exits without making any
  // subtype query leaves the previous test's accumulator and
  // hashmap pinned on this thread. Future cache tests should be
  // free to assume an empty cache on entry without remembering to
  // call subtype_cache_clear themselves.
  subtype_cache_clear();
  pass_opt_init(&opt);
  opt.argv0 = test_argv0;
  codegen_pass_init(&opt);
  module_init(&opt);
  program = NULL;
  module = NULL;
  file = NULL;
  compile = NULL;
  _builtin_src = _builtin;
  _first_pkg_path = "prog";
  module_clear_magic(&opt);
  opt.verbosity = VERBOSITY_QUIET;
  opt.check_tree = true;
  opt.verify = true;
  opt.allow_test_symbols = true;
#if defined(PONY_DEFAULT_PIC)
#  if (PONY_DEFAULT_PIC == true) || (PONY_DEFAULT_PIC == false)
    opt.pic = PONY_DEFAULT_PIC;
#  else
#    error "PONY_DEFAULT_PIC must be true or false"
#  endif
#elif defined(__pic__) || defined(__PIC__) || defined(__pie__) || defined(__PIE__)
  // The PIC-ness of the JIT-compiled code must match the PIC-ness of the
  // executable's code.
  opt.pic = true;
#endif
  last_pass = PASS_PARSE;
}


void PassTest::TearDown()
{
  // Each scope has to be closed. An open one keeps its unfolds, which have the
  // source positions of the first use of an alias.
  EXPECT_EQ((size_t)0, unfold_scope_count());

  if(compile != NULL)
  {
    codegen_cleanup(compile);
    POOL_FREE(compile_t, compile);
    compile = NULL;
  }
  for(ast_t* typeexpr : _typeexprs)
    ast_free(typeexpr);

  _typeexprs.clear();
  ast_free(program);
  program = NULL;
  module = NULL;
  file = NULL;
  last_pass = PASS_PARSE;
  module_done(&opt);
  codegen_pass_cleanup(&opt);
  pass_opt_done(&opt);
}


const char* PassTest::default_builtin()
{
  return _builtin;
}


std::string PassTest::builtin_with_array_methods(const std::string& methods,
  const std::string& types)
{
  std::string builtin = std::string("use @cb[None](...)\n") +
    default_builtin();
  std::string create = "  new create(len: USize = 0) => true\n";
  size_t pos = builtin.find(create);
  pony_assert(pos != std::string::npos);
  builtin.insert(pos, methods);
  return builtin + "\n" + types;
}

void PassTest::set_builtin(const char* src)
{
  _builtin_src = src;
}

void PassTest::add_source_loc_to_builtin()
{
  _extended_builtin = std::string(_builtin) +
    "interface val SourceLoc\n"
    "  fun file(): String\n"
    "  fun type_name(): String\n"
    "  fun method_name(): String\n"
    "  fun line(): USize\n"
    "  fun pos(): USize\n";
  _builtin_src = _extended_builtin.c_str();
}


void PassTest::add_module(const char* path, const char* src)
{
  module_add_magic_src(path, src, &opt);
}


void PassTest::add_module_path(const char* path, const char* real_dir)
{
  module_add_magic_path(path, real_dir, &opt);
}


void PassTest::default_module_name(const char* path)
{
  _first_pkg_path = path;
}


size_t PassTest::ref_count(ast_t* ast, const char* name)
{
  if(ast == NULL)
    return 0;

  size_t count = 0;
  symtab_t* symtab = ast_get_symtab(ast);

  if(symtab != NULL && symtab_find(symtab, stringtab(opt.strtab, name), NULL) != NULL)
    count = 1;

  for(ast_t* p = ast_child(ast); p != NULL; p = ast_sibling(p))
    count += ref_count(p, name);

  return count;
}


void PassTest::check_ast_same(ast_t* expect, ast_t* actual,
  bool generated_create)
{
  ASSERT_NE((void*)NULL, expect);
  ASSERT_NE((void*)NULL, actual);

  errors_t *errors = errors_alloc();

  hygienic_ids_t ids;

  if(!compare_asts(expect, actual, ids, generated_create, errors))
  {
    printf("Expected:\n");
    ast_print(expect, 80);
    printf("Got:\n");
    ast_print(actual, 80);
    errors_print(errors);
    ASSERT_TRUE(false);
  }

  errors_free(errors);
}


void PassTest::test_compile(const char* src, const char* pass)
{
  DO(build_module(pass, src, _first_pkg_path, true, NULL, false));

  module = ast_child(program);
  file = ast_child(module);
}


void PassTest::test_compile_or_error(const char* src, const char* pass)
{
  DO(build_module(pass, src, _first_pkg_path, false, NULL, false));
}


void PassTest::test_compile_resume(const char* pass)
{
  DO(build_module(pass, NULL, NULL, true, NULL, true));
}


void PassTest::test_expected_errors_resume(const char* pass,
  const char** errors)
{
  DO(build_module(pass, NULL, NULL, false, errors, true));

  module = NULL;
  file = NULL;
  ASSERT_EQ((void*)NULL, program);
}


void PassTest::test_error(const char* src, const char* pass)
{
  DO(build_module(pass, src, _first_pkg_path, false, NULL, false));

  module = NULL;
  file = NULL;
  ASSERT_EQ((void*)NULL, program);
}


void PassTest::test_expected_errors(const char* src, const char* pass,
  const char** errors)
{
  DO(build_module(pass, src, _first_pkg_path, false, errors, false));

  module = NULL;
  file = NULL;
  ASSERT_EQ((void*)NULL, program);
}


void PassTest::test_expected_error_frames(const char* src, const char* pass,
  const char** errors, const char*** frames)
{
  PassTest::test_expected_errors(src, pass, errors);

  size_t expected_count = 0;
  while(frames[expected_count] != NULL)
  {
    expected_count++;
  }

  ASSERT_EQ(expected_count, stored_errors(opt.check.errors));

  size_t frame = 0;
  errormsg_t* e = errors_get_first(opt.check.errors);
  while(e != NULL) {
    const char** expected_errors = frames[frame];

    {
      size_t expected_count = 0;
      while(expected_errors[expected_count] != NULL)
      {
        expected_count++;
      }

      size_t error_count = 0;
      errormsg_t* ef = e->frame;
      while(ef != NULL)
      {
        error_count++;
        ef = ef->frame;
      }

      ASSERT_EQ(expected_count, error_count);
    }

    for(errormsg_t* ef = e->frame; ef != NULL; ef = ef->frame)
    {
      const char* expected_error = *expected_errors;
      EXPECT_FALSE(strstr(ef->msg, expected_error) == NULL)
        << "Actual error: " << ef->msg
        << "\nExpected error: " << expected_error;
      expected_errors++;
    }

    e = e->next;
    frame++;
  }
}


void PassTest::test_expected_error_with_frame(const char* src,
  const char* pass, const char* error, const char* frame)
{
  const char* errors[] = {error, NULL};
  DO(test_expected_errors(src, pass, errors));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((errormsg_t*)NULL, e);
  bool found = false;
  std::string actual;

  for(errormsg_t* ef = e->frame; ef != NULL; ef = ef->frame)
  {
    actual += std::string("\n  ") + ef->msg;

    if(strstr(ef->msg, frame) != NULL)
      found = true;
  }

  EXPECT_TRUE(found) << "Expected frame: " << frame << "\nActual frames:"
    << actual;
}


void PassTest::check_error_at(size_t index, size_t line, size_t pos)
{
  errormsg_t* e = nth_error(index);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ(line, e->line);
  EXPECT_EQ(pos, e->pos);
}


void PassTest::check_error_info(size_t index, size_t line, size_t pos,
  const char* info, size_t info_line, size_t info_pos)
{
  DO(check_error_at(index, line, pos));
  errormsg_t* e = nth_error(index);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_STREQ(info, e->frame->msg);
  EXPECT_EQ(info_line, e->frame->line);
  EXPECT_EQ(info_pos, e->frame->pos);
}


void PassTest::check_every_error(const char* msg)
{
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);

  for(; e != NULL; e = e->next)
    EXPECT_STREQ(msg, e->msg);
}


bool PassTest::has_info(const char* info)
{
  return find_info(0, info) != NULL;
}


void PassTest::check_info_at(const char* info, size_t line, size_t pos)
{
  check_info_at(0, info, line, pos);
}


void PassTest::check_info_at(size_t index, const char* info, size_t line,
  size_t pos)
{
  errormsg_t* f = find_info(index, info);
  ASSERT_NE((void*)NULL, f) << "No Info line: " << info;
  EXPECT_EQ(line, f->line);
  EXPECT_EQ(pos, f->pos);
}


void PassTest::check_nth_info(size_t index, size_t n, const char* info,
  size_t line, size_t pos)
{
  errormsg_t* e = nth_error(index);
  ASSERT_NE((void*)NULL, e);
  errormsg_t* f = e->frame;

  for(size_t i = 0; (i < n) && (f != NULL); i++)
    f = f->frame;

  ASSERT_NE((void*)NULL, f);
  EXPECT_STREQ(info, f->msg);
  EXPECT_EQ(line, f->line);
  EXPECT_EQ(pos, f->pos);
}


void PassTest::check_info_count(size_t index, size_t count)
{
  errormsg_t* e = nth_error(index);
  ASSERT_NE((void*)NULL, e);
  size_t found = 0;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
    found++;

  EXPECT_EQ(count, found);
}


void PassTest::check_error_line(size_t index, size_t line)
{
  errormsg_t* e = nth_error(index);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ(line, e->line);
}


void PassTest::check_error_source(size_t index, size_t line,
  const char* source_sub)
{
  errormsg_t* e = nth_error(index);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ(line, e->line);
  ASSERT_NE((void*)NULL, e->source);
  EXPECT_NE(nullptr, strstr(e->source, source_sub))
    << "source line: " << e->source;
}


void PassTest::check_frame_exact(size_t index, const char* info)
{
  errormsg_t* f = find_info(index, info);
  ASSERT_NE((void*)NULL, f) << "No Info line: " << info;
}


void PassTest::check_frame_contains(size_t index, const char* needle)
{
  errormsg_t* e = nth_error(index);
  ASSERT_NE((void*)NULL, e);

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, needle) != NULL)
      return;
  }

  FAIL() << "No Info line on error " << index << " containing: " << needle;
}


void PassTest::check_frame_at_line(size_t index, size_t line, const char* info,
  const char* source_sub)
{
  errormsg_t* e = nth_error(index);
  ASSERT_NE((void*)NULL, e);

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if((f->line == line) && (strcmp(f->msg, info) == 0))
    {
      if(source_sub != NULL)
      {
        ASSERT_NE((void*)NULL, f->source);
        EXPECT_NE(nullptr, strstr(f->source, source_sub))
          << "source line: " << f->source;
      }
      return;
    }
  }

  FAIL() << "No Info line at line " << line << " matching: " << info;
}


void PassTest::check_no_frame_contains(size_t index, const char* needle)
{
  errormsg_t* e = nth_error(index);
  ASSERT_NE((void*)NULL, e);

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    ASSERT_EQ(nullptr, strstr(f->msg, needle))
      << "Unexpected Info line: " << f->msg;
  }
}


void PassTest::check_unassigned_order(const char* names, size_t line)
{
  size_t count = strlen(names);
  ASSERT_EQ(count, stored_errors(opt.check.errors));
  errormsg_t* e = errors_get_first(opt.check.errors);

  for(size_t i = 0; i < count; i++, e = e->next)
  {
    std::string msg = std::string("Local variable ") + names[i] +
      " is not assigned a value in all code paths";
    EXPECT_STREQ(msg.c_str(), e->msg);
    EXPECT_EQ(line + i, e->line);
  }
}


errormsg_t* PassTest::nth_error(size_t index)
{
  errormsg_t* e = errors_get_first(opt.check.errors);

  for(size_t i = 0; (i < index) && (e != NULL); i++)
    e = e->next;

  return e;
}


errormsg_t* PassTest::find_info(size_t index, const char* info)
{
  errormsg_t* e = nth_error(index);
  if(e == NULL)
    return NULL;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if(strcmp(f->msg, info) == 0)
      return f;
  }

  return NULL;
}


void PassTest::test_equiv(const char* actual_src, const char* actual_pass,
  const char* expect_src, const char* expect_pass)
{
  DO(build_module(expect_pass, expect_src, "expect", true, NULL, false));
  ast_t* expect_ast = program;
  ast_t* expect_module = ast_child(expect_ast);
  program = NULL;

  DO(test_compile(actual_src, actual_pass));

  DO(check_ast_same(expect_module, module));
  ast_free(expect_ast);
}


ast_t* PassTest::type_of(const char* name)
{
  pony_assert(name != NULL);
  pony_assert(program != NULL);
  return type_of_within(program, name);
}


ast_t* PassTest::typeexpr_of(token_id id,
  std::initializer_list<const char*> names)
{
  pony_assert((id == TK_UNIONTYPE) || (id == TK_ISECTTYPE));
  ast_t* typeexpr = NULL;

  for(const char* name : names)
  {
    ast_t* type = type_of(name);
    pony_assert(type != NULL);

    if(typeexpr == NULL)
    {
      typeexpr = ast_from(type, id);
      _typeexprs.push_back(typeexpr);
    }

    ast_append(typeexpr, type);
  }

  return typeexpr;
}


ast_t* PassTest::numeric_literal(uint64_t num)
{
  pony_assert(program != NULL);
  return numeric_literal_within(program, num);
}


ast_t* PassTest::lookup_in(ast_t* ast, const char* name)
{
  pony_assert(ast != NULL);
  pony_assert(name != NULL);

  symtab_t* symtab = ast_get_symtab(ast);
  pony_assert(symtab != NULL);

  return symtab_find(symtab, stringtab(opt.strtab, name), NULL);
}


ast_t* PassTest::lookup_type(const char* name)
{
  pony_assert(module != NULL);
  return lookup_in(module, name);
}


ast_t* PassTest::lookup_member(const char* type_name, const char* member_name)
{
  pony_assert(type_name != NULL);
  pony_assert(member_name != NULL);

  ast_t* type = lookup_type(type_name);
  pony_assert(type != NULL);

  return lookup_in(type, member_name);
}


// Private methods

void PassTest::build_module(const char* pass, const char* src,
  const char* module_name, bool check_good, const char** expected_errors,
  bool resume)
{
  ASSERT_NE((void*)NULL, pass);

  if(!resume)
  {
    ASSERT_NE((void*)NULL, src);
    ASSERT_NE((void*)NULL, module_name);

    if(compile != NULL)
    {
      codegen_cleanup(compile);
      POOL_FREE(compile_t, compile);
      compile = NULL;
    }
    ast_free(program);
    program = NULL;
    module = NULL;
    file = NULL;
    last_pass = PASS_PARSE;

#ifndef PONY_PACKAGES_DIR
#  error Packages directory undefined
#else
    if(_builtin_src != NULL)
    {
      module_add_magic_src("builtin", _builtin_src, &opt);
    } else {
      char path[FILENAME_MAX];
      path_cat(PONY_PACKAGES_DIR, "builtin", path);
      module_add_magic_path("builtin", path, &opt);
    }
#endif

    module_add_magic_src(module_name, src, &opt);

    ASSERT_TRUE(limit_passes(&opt, pass)) << "no pass is called " << pass;
    program = program_load(stringtab(opt.strtab, module_name), &opt);

    if((program != NULL) && (opt.limit >= PASS_REACH))
    {
      compile = POOL_ALLOC(compile_t);

      if(!codegen_gen_test(compile, program, &opt, PASS_PARSE))
      {
        codegen_cleanup(compile);
        POOL_FREE(compile_t, compile);
        ast_free(program);
        compile = NULL;
        program = NULL;
      }
    }
  } else {
    ASSERT_NE((void*)NULL, program);

    ASSERT_TRUE(limit_passes(&opt, pass)) << "no pass is called " << pass;

    if(ast_passes_program(program, &opt))
    {
      if(opt.limit >= PASS_REACH)
      {
        if(compile == NULL)
          compile = POOL_ALLOC(compile_t);

        if(!codegen_gen_test(compile, program, &opt, last_pass))
        {
          codegen_cleanup(compile);
          POOL_FREE(compile_t, compile);
          ast_free(program);
          compile = NULL;
          program = NULL;
        }
      }
    } else {
      ast_free(program);
      program = NULL;
    }
  }

  last_pass = opt.limit;

  if(expected_errors != NULL)
    DO(check_expected_errors(expected_errors));

  if(check_good)
  {
    errors_print(opt.check.errors);

    ASSERT_NE((void*)NULL, program);
  }
}


void PassTest::check_expected_errors(const char** expected_errors)
{
  const char* expected_error = *expected_errors;
  size_t expected_count = 0;
  while(expected_error != NULL)
  {
    expected_count++;
    expected_error = expected_errors[expected_count];
  }

  ASSERT_EQ(expected_count, stored_errors(opt.check.errors));

  errormsg_t* e = errors_get_first(opt.check.errors);
  for(size_t i = 0; i < expected_count; i++)
  {
    expected_error = expected_errors[i];

    if((e == NULL) || (expected_error == NULL))
      break;

    EXPECT_TRUE(strstr(e->msg, expected_error) != NULL)
      << "Actual error: " << e->msg
      << "\nExpected error: " << expected_error;
    e = e->next;
  }
}


ast_t* PassTest::type_of_within(ast_t* ast, const char* name)
{
  pony_assert(ast != NULL);
  pony_assert(name != NULL);

  // Is this node the definition we're looking for?
  switch(ast_id(ast))
  {
    case TK_PARAM:
    case TK_LET:
    case TK_VAR:
    case TK_FLET:
    case TK_FVAR:
      if(strcmp(name, ast_name(ast_child(ast))) == 0)
      {
        // Match found
        return ast_childidx(ast, 1);
      }

      break;

    default:
      break;
  }

  // Check children.
  for(ast_t* p = ast_child(ast); p != NULL; p = ast_sibling(p))
  {
    ast_t* r = type_of_within(p, name);

    if(r != NULL)
      return r;
  }

  // Not found.
  return NULL;
}


ast_t* PassTest::numeric_literal_within(ast_t* ast, uint64_t num)
{
  pony_assert(ast != NULL);

  // Is this node the definition we're looking for?
  if (ast_id(ast) == TK_INT && lexint_cmp64(ast_int(ast), num) == 0)
  {
    return ast;
  }

  // Check children.
  for(ast_t* p = ast_child(ast); p != NULL; p = ast_sibling(p))
  {
    ast_t* r = numeric_literal_within(p, num);

    if(r != NULL)
      return r;
  }

  // Not found.
  return NULL;
}


// Environment methods

void Environment::SetUp()
{
  codegen_llvm_init();
}

void Environment::TearDown()
{
  codegen_llvm_shutdown();
}


// Stored for OpenBSD, which needs argv0 to locate the executable path.
const char* test_argv0 = NULL;

int main(int argc, char** argv)
{
  test_argv0 = argv[0];
  testing::InitGoogleTest(&argc, argv);
  testing::AddGlobalTestEnvironment(new Environment());
  return RUN_ALL_TESTS();
}

const char* const uncompared_types =
  TWO_GUARD_TYPE
  "interface Mid\n"
  "  fun turn(): Mid\n"
  "  fun swap(): Mid\n"
  TWO_GUARD_IN_INTERFACE
  "interface R5[V0, V1, V2, V3, V4]\n"
  "  fun turn(): R5[V1, V2, V3, V4, V0]\n"
  "  fun swap(): R5[V1, V0, V2, V3, V4]\n"
  TWO_GUARD_IN_INTERFACE
  "interface R3[V0, V1, V2]\n"
  "  fun turn(): R3[V1, V2, V0]\n"
  "  fun swap(): R3[V1, V0, V2]\n"
  TWO_GUARD_IN_INTERFACE
  "type Two is R5[U8, U16, U32, U64, U128]\n"
  "type Three is R3[U8, U16, U32]\n";

void force_downgrade(ast_t* arrow)
{
  ast_t* ctx = ast_from(arrow, TK_VIEWCTX);
  ast_append(ctx, ast_from(arrow, TK_NONE));
  ast_t* seg = ast_from(arrow, TK_VIEWSEG);
  ast_append(seg, ast_from(arrow, TK_NONE));
  ast_append(seg, ast_from(arrow, TK_VIEWFORCED));
  ast_append(ctx, seg);
  ast_arrow_set_view_ctx(arrow, ctx);
}

std::string ring_of_types(int count)
{
  std::string src;

  for(int i = 0; i < count; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string((i + 1) % count);
    src += "class K" + n + "\n"
      "  new create() => None\n"
      "  fun a(): K" + next + " => K" + next + "\n"
      "  fun b(): K" + n + " => K" + n + "\n"
      "interface J" + n + "\n"
      "  fun a(): J" + n + "\n"
      "  fun b(): J" + next + "\n";
  }

  return src;
}
