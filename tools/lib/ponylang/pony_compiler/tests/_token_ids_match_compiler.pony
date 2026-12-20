use "pony_test"
use "../pony_compiler"

use @lexer_print[Pointer[U8] val](id: TokenId)

class \nodoc\ iso _TokenIdsMatchCompiler is UnitTest
  """
  `TokenIds` repeats the compiler's token numbering. Adding a token to the
  compiler renumbers every token after it, so compare the names the compiler
  gives some of those ids with the names `TokenIds` expects.
  """
  fun name(): String => "TokenIds/match-compiler"

  fun apply(h: TestHelper) =>
    _check(h, TokenIds.tk_methodgroup(), "methodgroup")
    _check(h, TokenIds.tk_capentry(), "capentry")
    _check(h, TokenIds.tk_argorder(), "argorder")
    _check(h, TokenIds.tk_argindex(), "argindex")
    _check(h, TokenIds.tk_viewmods(), "viewmods")
    _check(h, TokenIds.tk_test_extra(), "$extra")

  fun _check(h: TestHelper, id: TokenId, expected: String) =>
    let p = @lexer_print(id)
    let actual =
      if p.is_null() then
        "<none>"
      else
        recover val String.copy_cstring(p) end
      end
    h.assert_eq[String](expected, actual, "token id " + id.string())
