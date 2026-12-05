use "files"
use "pony_test"

use "../pony_compiler"

class \nodoc\ _FixtureFacts is ASTVisitor
  """
  Collects the condition of each `if` and the name of each actor, in visiting
  order. The expr pass turns an `ifdef` into an `if` whose condition is `true`
  or `false`. An actor's name is an interned string, so reading it after
  `CompileSession.dispose()` reads from the string table.
  """
  let conditions: Array[String] = Array[String]
  let actors: Array[String] = Array[String]

  fun ref visit(ast: AST box): VisitResult =>
    if ast.id() == TokenIds.tk_if() then
      let cond =
        try
          ((ast.child() as AST).child() as AST).id()
        else
          -1
        end
      conditions.push(
        if cond == TokenIds.tk_true() then
          "true"
        elseif cond == TokenIds.tk_false() then
          "false"
        else
          "not a literal"
        end)
    elseif ast.id() == TokenIds.tk_actor() then
      try
        actors.push(((ast.child() as AST).token_value() as String).clone())
      end
    end
    Continue

primitive \nodoc\ _CompileOptionsFixture
  """
  Compile the compile_options fixture to the expr pass and return the
  conditions of its two `ifdef`s, the user flag `pony_compiler_test_flag` and
  then `debug`, followed by the names of its actors. When `session` is true,
  compiles through `CompileSession` and reads the AST after `dispose()`.
  Otherwise compiles through `Compiler.compile`.
  """
  fun apply(
    h: TestHelper,
    session: Bool,
    user_flags: Array[String] val,
    release: Bool)
    : Array[String] val
  =>
    let source_dir = Path.join(Path.dir(__loc.file()), "compile_options")
    let pony_path =
      try
        PonyPath(h.env) as String
      else
        h.fail("PONYPATH not set")
        return recover val Array[String] end
      end
    let path = FilePath(FileAuth(h.env.root), source_dir)
    let result: (Program val | Array[Error] val) =
      if session then
        let s =
          CompileSession(path, [pony_path], user_flags, release, PassExpr)
        let r: (Program val | Array[Error] val) =
          match \exhaustive\ s.program()
          | let p: Program val => p
          | None => s.errors()
          end
        s.dispose()
        r
      else
        Compiler.compile(path, [pony_path], user_flags, release, PassExpr)
      end
    match \exhaustive\ result
    | let program: Program val =>
      try
        let file = (program.module() as Module).file() as SourceFile
        let facts: _FixtureFacts ref = _FixtureFacts
        file.ast.visit(facts)
        let out = recover iso Array[String] end
        for c in facts.conditions.values() do
          out.push(c)
        end
        for a in facts.actors.values() do
          out.push(a)
        end
        consume out
      else
        h.fail("the compile_options fixture has no source file")
        recover val Array[String] end
      end
    | let errors: Array[Error] val =>
      h.fail(
        "compiling the compile_options fixture failed: " +
        try errors(0)?.msg else "no error messages" end)
      recover val Array[String] end
    end

primitive \nodoc\ _APIName
  fun apply(session: Bool): String =>
    if session then "CompileSession" else "Compiler.compile" end

class \nodoc\ iso _CompileUserFlags is UnitTest
  """
  A user flag passed to the compiler is defined for `ifdef`, through both
  `Compiler.compile` and `CompileSession`.
  """
  fun name(): String => "compile/user-flags"

  fun apply(h: TestHelper) =>
    for session in [false; true].values() do
      let without = _CompileOptionsFixture(h, session, [], true)
      let with_flag =
        _CompileOptionsFixture(h, session, ["pony_compiler_test_flag"], true)
      h.assert_array_eq[String](
        ["false"; "false"; "Main"], without, _APIName(session) + ", no flag")
      h.assert_array_eq[String](
        ["true"; "false"; "Main"], with_flag, _APIName(session) + ", flag")
    end

class \nodoc\ iso _CompileRelease is UnitTest
  """
  `debug` is defined for `ifdef` only when `release` is false, through both
  `Compiler.compile` and `CompileSession`.
  """
  fun name(): String => "compile/release"

  fun apply(h: TestHelper) =>
    for session in [false; true].values() do
      let release = _CompileOptionsFixture(h, session, [], true)
      let debug = _CompileOptionsFixture(h, session, [], false)
      h.assert_array_eq[String](
        ["false"; "false"; "Main"], release, _APIName(session) + ", release")
      h.assert_array_eq[String](
        ["false"; "true"; "Main"], debug, _APIName(session) + ", debug")
    end

class \nodoc\ _FirstNode is ASTVisitor
  """
  Finds the first node with the given token id, in visiting order.
  """
  let _id: TokenId
  var found: (AST box | None) = None

  new create(id: TokenId) =>
    _id = id

  fun ref visit(ast: AST box): VisitResult =>
    if ast.id() == _id then
      found = ast
      Stop
    else
      Continue
    end

class \nodoc\ iso _CompileSessionAfterDispose is UnitTest
  """
  After `dispose()`, `errors()` returns a single error that says the session
  was disposed, and `continue_to()`, `is_sendable()` and `is_subtype()` return
  `false`.
  """
  fun name(): String => "compile-session/after-dispose"

  fun apply(h: TestHelper) =>
    let pony_path =
      try
        PonyPath(h.env) as String
      else
        h.fail("PONYPATH not set")
        return
      end
    let tests_dir = Path.dir(__loc.file())
    let auth = FileAuth(h.env.root)
    let failing =
      CompileSession(
        FilePath(auth, Path.join(tests_dir, "compile_errors_03")),
        [pony_path]
        where limit = PassExpr)
    h.assert_eq[USize](3, failing.errors().size())
    failing.dispose()
    let after = failing.errors()
    h.assert_eq[USize](1, after.size())
    try
      h.assert_eq[String](
        "CompileSession.errors() was called after dispose().", after(0)?.msg)
    end
    h.assert_false(failing.continue_to(PassExpr))

    let working =
      CompileSession(
        FilePath(auth, Path.join(tests_dir, "compile_options")),
        [pony_path]
        where limit = PassExpr)
    try
      let program = working.program() as Program val
      let file = (program.module() as Module).file() as SourceFile
      let actor_finder: _FirstNode ref = _FirstNode(TokenIds.tk_actor())
      file.ast.visit(actor_finder)
      let main = actor_finder.found as AST box
      let type_finder: _FirstNode ref = _FirstNode(TokenIds.tk_nominal())
      file.ast.visit(type_finder)
      let env_type = type_finder.found as AST box
      let tag_cap = TokenIds.tk_tag()
      h.assert_true(working.is_subtype(main, tag_cap, main, tag_cap))
      h.assert_true(working.is_sendable(env_type))
      working.dispose()
      h.assert_false(working.is_subtype(main, tag_cap, main, tag_cap))
      h.assert_false(working.is_sendable(env_type))
    else
      working.dispose()
      h.fail("the compile_options fixture has no Main actor or Env type")
    end
