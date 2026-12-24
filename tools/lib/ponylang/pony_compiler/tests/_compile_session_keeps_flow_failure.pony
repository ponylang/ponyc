use "files"
use "pony_test"

use "../pony_compiler"

class \nodoc\ iso _CompileSessionKeepsFlowFailure is UnitTest
  """
  Main's loop consumes y and reassigns it on only some paths, so the
  flow pass reports an error. Continuing again, to PassFlow or
  PassVerify, fails with no new error: the flow checks do not run
  again, and the program keeps the failure.
  """
  fun name(): String => "compile-session/keeps-flow-failure"

  fun apply(h: TestHelper) ? =>
    let dir = Path.join(Path.dir(__loc.file()), "flow_failure")
    let session =
      CompileSession(
        FilePath(FileAuth(h.env.root), dir),
        PonyPath(h.env) as String where limit = PassExpr)
    h.assert_true(session.program() isnt None, "no program after expr")
    h.assert_false(session.continue_to(PassFlow))
    let first = session.errors().size()
    h.assert_true(first > 0)
    try
      h.assert_true(
        session.errors()(0)?.msg.contains("consumed when the loop exits"))
    else
      h.fail("no flow error")
    end
    h.assert_false(session.continue_to(PassFlow))
    h.assert_eq[USize](first, session.errors().size())
    h.assert_false(session.continue_to(PassVerify))
    h.assert_eq[USize](first, session.errors().size())
    session.dispose()
