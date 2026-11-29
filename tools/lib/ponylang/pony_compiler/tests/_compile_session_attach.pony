use "files"
use "pony_test"

use "../pony_compiler"

primitive \nodoc\ _ProvidedLabelBody
  """
  The id of the body of C's label(), which C gets from trait T, or None when
  the fixture has no such method.
  """
  fun apply(program: Program): (TokenId | None) =>
    try
      let file = (program.module() as Module).file() as SourceFile
      for entity in file.ast.children() do
        if (entity.id() == TokenIds.tk_class()) and
          ((entity(0)?.token_value() as String) == "C")
        then
          for member in entity(4)?.children() do
            if (member(1)?.token_value() as String) == "label" then
              return member(7)?.id()
            end
          end
        end
      end
    end
    None

class \nodoc\ iso _CompileSessionAttachesProvidedBodies is UnitTest
  """
  At the expr pass C's label(), which C gets from T, has no body. Continuing
  to verify gives it T's body, and continuing again still succeeds.
  """
  fun name(): String => "compile-session/attaches-provided-bodies"

  fun apply(h: TestHelper) ? =>
    let dir = Path.join(Path.dir(__loc.file()), "attach_ok")
    let session =
      CompileSession(
        FilePath(FileAuth(h.env.root), dir),
        PonyPath(h.env) as String where limit = PassExpr)
    try
      h.assert_eq[TokenId](
        TokenIds.tk_none(),
        _ProvidedLabelBody(session.program() as Program) as TokenId)
      h.assert_true(session.continue_to(PassVerify))
      h.assert_eq[TokenId](
        TokenIds.tk_seq(),
        _ProvidedLabelBody(session.program() as Program) as TokenId)
      h.assert_true(session.continue_to(PassFinaliser))
    else
      session.dispose()
      error
    end
    session.dispose()

class \nodoc\ iso _CompileSessionKeepsAttachFailure is UnitTest
  """
  C takes T's label() under both T[U8] and T[String] without defining it, so
  attaching provided bodies fails. Continuing a second time fails again
  without attaching again, so no new error is reported, and C's label() still
  has no body.
  """
  fun name(): String => "compile-session/keeps-attach-failure"

  fun apply(h: TestHelper) ? =>
    let dir = Path.join(Path.dir(__loc.file()), "attach_conflict")
    let session =
      CompileSession(
        FilePath(FileAuth(h.env.root), dir),
        PonyPath(h.env) as String where limit = PassExpr)
    h.assert_false(session.continue_to(PassVerify))
    let first = session.errors().size()
    h.assert_false(session.continue_to(PassVerify))
    h.assert_eq[USize](first, session.errors().size())
    try
      h.assert_eq[TokenId](
        TokenIds.tk_none(),
        _ProvidedLabelBody(session.program() as Program) as TokenId)
    else
      h.fail("no program, or C has no label()")
    end
    session.dispose()
