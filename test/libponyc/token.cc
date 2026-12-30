#include <gtest/gtest.h>
#include <string>
#include <platform.h>

#include <ast/ast.h>
#include <ast/token.h>
#include <ast/stringtab.h>


#define TEST_TOKEN_PRINT_ESCAPED(str, str_len, expected) \
  { token_t* token = token_new(TK_STRING); \
    token_set_string(token, str, str_len, tab); \
    char* escaped = token_print_escaped(token); \
    EXPECT_TRUE(strcmp(expected, escaped) == 0) \
      << "Actual escaped string: " << escaped; \
    token_free_escaped(escaped); \
    token_free(token); }


#ifdef PLATFORM_IS_WINDOWS
#  define NULL_DEVICE "NUL"
#else
#  define NULL_DEVICE "/dev/null"
#endif


class TokenTest: public testing::Test
{
protected:
  strtable_t* tab;
  void SetUp() override { tab = stringtab_new(); }
  void TearDown() override { stringtab_free(tab); }

  void print_string_ast(const char* str, size_t str_len)
  {
    FILE* fp = fopen(NULL_DEVICE, "w");
    ASSERT_NE(nullptr, fp);
    token_t* token = token_new(TK_STRING);
    token_set_string(token, str, str_len, tab);
    ast_t* ast = ast_token(token);
    ast_fprint(fp, ast, 80);
    fclose(fp);
    ast_free(ast);
  }
};


TEST_F(TokenTest, PrintEscapedString)
{
  TEST_TOKEN_PRINT_ESCAPED(
    "foo", 3,
    "foo");
}


TEST_F(TokenTest, PrintEscapedStringContainingDoubleQuotes)
{
  TEST_TOKEN_PRINT_ESCAPED(
    "foo\"bar\"baz", 11,
    "foo\\\"bar\\\"baz");
}


TEST_F(TokenTest, PrintEscapedStringContainingBackslashes)
{
  TEST_TOKEN_PRINT_ESCAPED(
    "foo\\bar\\baz", 11,
    "foo\\\\bar\\\\baz");
}


TEST_F(TokenTest, PrintEscapedStringContainingNullBytes)
{
  TEST_TOKEN_PRINT_ESCAPED(
    "foo\0bar\0baz", 11,
    "foo\\0bar\\0baz");
}


// These tests fail through the pool's debug check, which aborts when a block
// is freed with a size from a different size class than its allocation. Pool
// size classes (ponyint_pool_index in pool.c) are powers of two up to 1 MiB.
// Each test puts the escaped string plus its terminating NUL on one side of a
// class edge.
TEST_F(TokenTest, PrintAstStringOneByteBelowPowerOfTwoLength)
{
  // With its NUL, a 31-byte string fills the 32-byte class.
  print_string_ast("0123456789abcdef0123456789abcde", 31);
}


TEST_F(TokenTest, PrintAstStringWithPowerOfTwoLength)
{
  // With its NUL, a 32-byte string needs the 64-byte class.
  print_string_ast("0123456789abcdef0123456789abcdef", 32);
}


TEST_F(TokenTest, PrintAstEscapedStringWithPowerOfTwoLength)
{
  // 31 bytes, one of which is escaped, so the escaped string has 32 bytes.
  print_string_ast("0123456789abcdef0123456789abcd\"", 31);
}


TEST_F(TokenTest, PrintAstStringWithLargestPoolClassLength)
{
  // With its NUL, a 1 MiB string needs a block larger than any size class.
  std::string str(1024 * 1024, 'a');
  print_string_ast(str.c_str(), str.size());
}


TEST_F(TokenTest, OmittedSyntaxBelongsToCopiesOnly)
{
  ast_t* method = ast_blank(TK_FUN);
  ast_t* cap = ast_blank(TK_NONE);
  ast_t* result = ast_blank(TK_NONE);
  ast_record_omissions(method, cap, result);

  ast_t* copy = ast_dup(method);
  EXPECT_TRUE(ast_omitted_cap(copy));
  EXPECT_TRUE(ast_omitted_result(copy));

  ast_t* generated[] = {
    ast_from(method, TK_FUN),
    ast_from_string(method, "name", tab),
    ast_from_capentry(method, 0, 0),
    ast_from_argindex(method, 0),
    ast_from_int(method, 1),
    ast_from_float(method, 1.0)
  };

  for(ast_t* node : generated)
  {
    EXPECT_FALSE(ast_omitted_cap(node));
    EXPECT_FALSE(ast_omitted_result(node));
    ast_free(node);
  }

  ast_free(copy);
  ast_free(result);
  ast_free(cap);
  ast_free(method);
}
