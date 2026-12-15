use "files"
use "pony_test"

use "../pony_compiler"

use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @sysconf[ILong](name: I32)

actor \nodoc\ _DroppedSession
  """
  Compiles `fixture` in a `CompileSession` and then keeps no reference to the
  session, so a collection of this actor between behaviours runs the session's
  finaliser. The checks are in a later behaviour.

  `expect_program` says whether the compile must give a `Program`. With
  `continue_to`, the session then continues to that pass. With `keep_program`,
  the actor keeps the `Program`, and after the session is collected it looks up
  the type `Main` by name in the program's package. The lookup interns the
  name in the program's string table, so it uses freed memory if the session's
  finaliser freed the table. The test fails when the lookup finds nothing.
  Without `keep_program` there is nothing left to check, and the test passes
  when the collection doesn't crash the process. A finaliser that frees the
  wrong thing doesn't always crash it.
  """
  let _h: TestHelper
  var _program: (Program | None) = None

  new create(
    h: TestHelper,
    fixture: String,
    limit: PassId,
    expect_program: Bool,
    keep_program: Bool,
    dispose: Bool,
    continue_to: (PassId | None) = None)
  =>
    _h = h
    let pony_path =
      try
        PonyPath(h.env) as String
      else
        h.fail("PONYPATH not set")
        h.complete(false)
        return
      end
    let dir = Path.join(Path.dir(__loc.file()), fixture)
    let session =
      CompileSession(
        FilePath(FileAuth(h.env.root), dir), pony_path where limit = limit)
    h.assert_eq[Bool](expect_program, session.program() isnt None)
    match continue_to
    | let pass: PassId => h.assert_true(session.continue_to(pass))
    end
    if keep_program then
      _program = session.program()
    end
    if dispose then
      session.dispose()
    end
    @pony_triggergc(@pony_ctx())
    _collected(keep_program)

  be _collected(keep_program: Bool) =>
    if keep_program then
      try
        let package = (_program as Program).ast.child() as AST
        _h.assert_true(package.find_in_scope("Main") isnt None)
      else
        _h.fail("the program has no package")
      end
    end
    _h.complete(true)

class \nodoc\ iso _CompileSessionFinalKeepsProgram is UnitTest
  """
  A session that is collected without `dispose()` leaves its `Program` and the
  program's string table usable.
  """
  fun name(): String => "compile-session/final-keeps-program"

  fun apply(h: TestHelper) =>
    h.long_test(60_000_000_000)
    _DroppedSession(
      h, "simple", PassExpr
      where expect_program = true, keep_program = true, dispose = false)

class \nodoc\ iso _CompileSessionFinalWithProgram is UnitTest
  """
  A session and its `Program` can be collected in the same collection.
  """
  fun name(): String => "compile-session/final-with-program"

  fun apply(h: TestHelper) =>
    h.long_test(60_000_000_000)
    _DroppedSession(
      h, "simple", PassExpr
      where expect_program = true, keep_program = false, dispose = false)

class \nodoc\ iso _CompileSessionFinalAfterContinue is UnitTest
  """
  A session that continued to a later pass can be collected without
  `dispose()`, and leaves its `Program` usable.
  """
  fun name(): String => "compile-session/final-after-continue"

  fun apply(h: TestHelper) =>
    h.long_test(60_000_000_000)
    _DroppedSession(
      h, "simple", PassParse
      where expect_program = true, keep_program = true, dispose = false,
      continue_to = PassFinaliser)

class \nodoc\ iso _CompileSessionFinalAfterContinueWithProgram is UnitTest
  """
  A session that continued to a later pass can be collected in the same
  collection as its `Program`.
  """
  fun name(): String => "compile-session/final-after-continue-with-program"

  fun apply(h: TestHelper) =>
    h.long_test(60_000_000_000)
    _DroppedSession(
      h, "simple", PassParse
      where expect_program = true, keep_program = false, dispose = false,
      continue_to = PassFinaliser)

class \nodoc\ iso _CompileSessionFinalAfterMissingDirectory is UnitTest
  """
  A session for a directory that doesn't exist has no `Program`. It can be
  collected without `dispose()`.
  """
  fun name(): String => "compile-session/final-after-missing-directory"

  fun apply(h: TestHelper) =>
    h.long_test(60_000_000_000)
    _DroppedSession(
      h, "no_such_fixture", PassExpr
      where expect_program = false, keep_program = false, dispose = false)

class \nodoc\ iso _CompileSessionFinalAfterCompileError is UnitTest
  """
  A session whose source has compile errors has no `Program`. It can be
  collected without `dispose()`.
  """
  fun name(): String => "compile-session/final-after-compile-error"

  fun apply(h: TestHelper) =>
    h.long_test(60_000_000_000)
    _DroppedSession(
      h, "compile_errors_01", PassExpr
      where expect_program = false, keep_program = false, dispose = false)

class \nodoc\ iso _CompileSessionFinalAfterDispose is UnitTest
  """
  Collecting a disposed session doesn't free its compilation state again.
  """
  fun name(): String => "compile-session/final-after-dispose"

  fun apply(h: TestHelper) =>
    h.long_test(60_000_000_000)
    _DroppedSession(
      h, "simple", PassExpr
      where expect_program = true, keep_program = true, dispose = true)

class \nodoc\ iso _CompileSessionFinalBeforeExprKeepsProgram is UnitTest
  """
  A session that stopped after the flatten pass and before the expr pass holds
  copies of the viewpoint types over a type alias, which the compiler checks at
  the expr pass. Collecting the session frees them and leaves the `Program`
  and the program's string table usable.
  """
  fun name(): String => "compile-session/final-before-expr-keeps-program"

  fun apply(h: TestHelper) =>
    h.long_test(60_000_000_000)
    _DroppedSession(
      h, "viewpoint_alias", PassTraits
      where expect_program = true, keep_program = true, dispose = false)

class \nodoc\ iso _CompileSessionFinalBeforeExprWithProgram is UnitTest
  """
  A session that stopped before the expr pass can be collected in the same
  collection as its `Program`.
  """
  fun name(): String => "compile-session/final-before-expr-with-program"

  fun apply(h: TestHelper) =>
    h.long_test(60_000_000_000)
    _DroppedSession(
      h, "viewpoint_alias", PassTraits
      where expect_program = true, keep_program = false, dispose = false)

primitive \nodoc\ _ResidentMemory
  """
  The resident memory of this process in bytes, from `/proc/self/statm`.
  """
  fun apply(auth: FileAuth): USize ? =>
    let file = File.open(FilePath(auth, "/proc/self/statm"))
    let fields = file.read_string(256)
    file.dispose()
    // The second field is the number of resident pages. 30 is _SC_PAGESIZE on
    // Linux.
    fields.split(" ")(1)?.usize()? * @sysconf(30).usize()

actor \nodoc\ _UndisposedSessions
  """
  Measures whether sessions that are never disposed keep their compilation
  state. Each session is made with no package search path, so its compile
  fails before it loads any source and the session has no `Program`. Each is
  made in its own behaviour with a collection after it.

  The actor makes `_chunks` chunks of `_chunk_size` sessions and reads the
  resident memory of the process after each chunk. A session that keeps its
  state keeps about 10 KB of resident memory with 4 KB pages, nearly all of it
  the string table; the allocation is larger. A session that frees its state
  in its finaliser adds nothing. The first chunk isn't counted: later sessions
  reuse the memory that the first ones allocate. The test fails when more than
  half of the other chunks each grew by more than `_allowed`. One chunk can
  grow or shrink for a reason that has nothing to do with sessions, so one
  chunk decides nothing.

  The measurement doesn't cover a session that has a `Program`, memory that
  the process allocated and never touched, or a leak of less than `_allowed`
  for `_chunk_size` sessions. So it doesn't notice state other than the string
  table that isn't freed. It isn't valid on an AddressSanitizer build, which
  keeps freed memory resident for a while. The test fails on a host where
  `/proc/self/statm` can't be read.
  """
  let _h: TestHelper
  let _auth: FileAuth
  let _path: FilePath
  let _chunks: USize = 11
  let _chunk_size: USize = 100
  let _allowed: ISize = 400 * 1024
  let _growth: Array[ISize] = Array[ISize]
  var _last: USize = 0

  new create(h: TestHelper) =>
    _h = h
    _auth = FileAuth(h.env.root)
    _path =
      FilePath(_auth, Path.join(Path.dir(__loc.file()), "no_such_fixture"))
    _chunk(_chunks, _chunk_size)

  be _chunk(chunks: USize, remaining: USize) =>
    if remaining > 0 then
      CompileSession(_path)
      @pony_triggergc(@pony_ctx())
      _chunk(chunks, remaining - 1)
      return
    end

    let now =
      try
        _ResidentMemory(_auth)?
      else
        _h.fail("can't read /proc/self/statm")
        _h.complete(false)
        return
      end
    if chunks < _chunks then
      _growth.push(now.isize() - _last.isize())
    end
    _last = now

    if chunks > 1 then
      _chunk(chunks - 1, _chunk_size)
    else
      _finish()
    end

  fun _finish() =>
    var grew: USize = 0
    let report = recover iso String end
    for growth in _growth.values() do
      if growth > _allowed then
        grew = grew + 1
      end
      report.append(" " + growth.string())
    end
    _h.log("resident memory growth in bytes for each chunk:" + report.clone())
    _h.assert_true(
      grew <= (_growth.size() / 2),
      grew.string() + " of " + _growth.size().string() + " chunks of " +
      _chunk_size.string() + " sessions that weren't disposed grew resident " +
      "memory by more than " + _allowed.string() + " bytes:" + consume report)
    _h.complete(true)

class \nodoc\ iso _CompileSessionFinalFreesState is UnitTest
  """
  A session that is collected without `dispose()` frees its compilation state.

  The test measures the resident memory of the whole process, so it only
  measures when the tests run one at a time, with `--sequential`.
  """
  fun name(): String => "compile-session/final-frees-state"

  fun apply(h: TestHelper) =>
    // PonyTest's option for running one test at a time.
    if not h.env.args.contains("--sequential", {(a, b) => a == b }) then
      h.env.out.print(name() + " didn't measure: it needs --sequential")
      return
    end
    h.long_test(120_000_000_000)
    _UndisposedSessions(h)
