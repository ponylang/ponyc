use "pony_test"
use "../pony_compiler"

use @lexer_print[Pointer[U8] val](id: TokenId)

class \nodoc\ iso _TokenIdsMatchCompiler is UnitTest
  """
  `TokenIds` repeats the compiler's token numbering. Adding a token to the
  compiler renumbers every token after it, so compare the names the compiler
  gives some of those ids with the names `TokenIds` expects. `TokenIds.string`
  repeats the numbering too, so check that it names some of those ids.
  """
  fun name(): String => "TokenIds/match-compiler"

  fun apply(h: TestHelper) =>
    _check(h, TokenIds.tk_cap_any(), "#any")
    _check(h, TokenIds.tk_cap_send_star(), "#send*")
    _check(h, TokenIds.tk_cap_any_star(), "#any*")
    _check(h, TokenIds.tk_this(), "this")
    _check(h, TokenIds.tk_methodgroup(), "methodgroup")
    _check(h, TokenIds.tk_capentry(), "capentry")
    _check(h, TokenIds.tk_argorder(), "argorder")
    _check(h, TokenIds.tk_argindex(), "argindex")
    _check(h, TokenIds.tk_viewmods(), "viewmods")
    _check(h, TokenIds.tk_viewctx(), "viewctx")
    _check(h, TokenIds.tk_viewseg(), "viewseg")
    _check(h, TokenIds.tk_viewsibs(), "viewsibs")
    _check(h, TokenIds.tk_viewforced(), "viewforced")
    _check(h, TokenIds.tk_omittedarg(), "omittedarg")
    _check(h, TokenIds.tk_dispatchthis(), "dispatchthis")
    _check(h, TokenIds.tk_dispatchthis_kept(), "dispatchthis_kept")
    _check(h, TokenIds.tk_newline(), "\\n")
    _check(h, TokenIds.tk_test_extra(), "$extra")
    h.assert_eq[String](
      "TK_CAP_ANY_STAR", TokenIds.string(TokenIds.tk_cap_any_star()))
    h.assert_eq[String]("TK_THIS", TokenIds.string(TokenIds.tk_this()))
    h.assert_eq[String]("TK_VIEWCTX", TokenIds.string(TokenIds.tk_viewctx()))
    h.assert_eq[String]("TK_VIEWSEG", TokenIds.string(TokenIds.tk_viewseg()))
    h.assert_eq[String]("TK_VIEWSIBS", TokenIds.string(TokenIds.tk_viewsibs()))
    h.assert_eq[String](
      "TK_VIEWFORCED", TokenIds.string(TokenIds.tk_viewforced()))
    h.assert_eq[String](
      "TK_OMITTEDARG", TokenIds.string(TokenIds.tk_omittedarg()))
    h.assert_eq[String](
      "TK_DISPATCHTHIS", TokenIds.string(TokenIds.tk_dispatchthis()))
    h.assert_eq[String](
      "TK_DISPATCHTHIS_KEPT",
      TokenIds.string(TokenIds.tk_dispatchthis_kept()))
    h.assert_eq[String]("TK_NEWLINE", TokenIds.string(TokenIds.tk_newline()))
    h.assert_eq[String](
      "TK_TEST_EXTRA", TokenIds.string(TokenIds.tk_test_extra()))

  fun _check(h: TestHelper, id: TokenId, expected: String) =>
    let p = @lexer_print(id)
    let actual =
      if p.is_null() then
        "<none>"
      else
        recover val String.copy_cstring(p) end
      end
    h.assert_eq[String](expected, actual, "token id " + id.string())
