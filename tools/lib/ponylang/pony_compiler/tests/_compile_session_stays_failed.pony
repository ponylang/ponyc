use "files"
use "pony_test"

use "../pony_compiler"

class \nodoc\ iso _CompileSessionStaysFailed is UnitTest
  """
  Continues sessions with a program that has an error. From the first pass that
  fails, continue_to returns false for every pass, and adds no errors. It
  returns true for the passes before that one, also after the failure.
  """
  fun name(): String => "compile-session/stays-failed"

  fun apply(h: TestHelper) ? =>
    // The error, the limit that it's found at, and the program.
    let programs: Array[(String, PassId, String)] =
      [
        ("Can't have fields in primitive", PassSyntax,
          "primitive P\n  let x: U8 = 0")
        ("primitive function must specify body", PassSyntax,
          "primitive P\n  fun f(): U8")
        ("class behaviours are not allowed", PassSyntax,
          "class C\n  be go() => None")
        ("can't reuse name 'value'", PassScope,
          "class C\n  fun update(value: U8, value: U8) => None")
        ("can't reuse name 'A'", PassScope, "class A\nclass A")
        ("couldn't locate this path", PassScope,
          "use \"there_is_no_package_with_this_name\"")
        ("can't find definition of 'Missing'", PassNameResolution,
          "primitive P\n  fun f(x: Missing) => None")
        ("type alias 'T' can't be infinitely recursive", PassTypeAliasRecursion,
          "type T is (U8 | T)")
        ("no body found for method 'f'", PassTraits,
          "trait T\n  fun f()\nclass C is T")
        ("can't find declaration of 'missing'", PassRefer,
          "primitive P\n  fun f() => missing")
        ("function body isn't the result type", PassExpr,
          "primitive P\n  fun f(): U8 => \"\"")
        // The compiler finds this after the last pass that it runs.
        ("type argument is outside its constraint", PassExpr,
          """
          type C[A: Foo val] is Array[A]
          class Foo
            fun f(a: Any tag = object fun g(x: box->C[Foo ref]) => None end) =>
              None
          """)
        ("can't use a consumed", PassFlow,
          """
          class C
          primitive P
            fun f(c: C iso) =>
              let d: C iso = consume c
              let e: C iso = consume c
          """)
        ("function signature is not marked as partial", PassVerify,
          "primitive P\n  fun f() => error")
        ("_final cannot create actors or send messages", PassFinaliser,
          "actor A\nprimitive P\n  fun _final() => A")
        ("in a module with no C source files", PassC, "use \"cdefine:FOO=1\"")
      ]
    let dir = FilePath.mkdtemp(FileAuth(h.env.root), "stays_failed")?
    try
      for (i, (message, fails, source)) in programs.pairs() do
        let package = dir.join(i.string())?
        package.mkdir()
        with file = CreateFile(package.join("main.pony")?) as File do
          file.print(source)
          file.print("actor Main\n  new create(env: Env) => None")
        end
        _step(h, message, package, PassParse, fails)?
        if fails() > PassExpr() then
          _step(h, message, package, PassExpr, fails)?
        end
        _jump(h, message, package, fails)?
      end
    else
      h.fail("couldn't write the programs or start a session")
    then
      dir.remove()
    end

  fun _limits(): Array[PassId] =>
    [ PassParse; PassSyntax; PassSugar; PassScope; PassImport
      PassNameResolution; PassTypeAliasRecursion; PassFlatten; PassTraits
      PassRefer; PassExpr; PassFlow; PassVerify; PassFinaliser; PassC ]

  fun _step(
    h: TestHelper,
    message: String,
    package: FilePath,
    start: PassId,
    fails: PassId)
    ?
  =>
    """
    Continue to one pass after the other, twice each.
    """
    let session = _session(h, package, start)?
    var errors: USize = 0
    for limit in _limits().values() do
      if limit() >= start() then
        errors = _continue(h, message, session, limit, fails, errors)
        errors = _continue(h, message, session, limit, fails, errors)
      end
    end
    _continue(h, message, session, start, fails, errors)
    session.dispose()

  fun _jump(
    h: TestHelper,
    message: String,
    package: FilePath,
    fails: PassId)
    ?
  =>
    """
    Continue to the last pass at once, and then to each of the others.
    """
    let session = _session(h, package, PassParse)?
    let errors = _continue(h, message, session, PassC, fails, 0)
    for limit in _limits().values() do
      _continue(h, message, session, limit, fails, errors)
    end
    session.dispose()

  fun _session(h: TestHelper, package: FilePath, start: PassId)
    : CompileSession ?
  =>
    let session =
      CompileSession(package, PonyPath(h.env) as String where limit = start)
    h.assert_true(session.program() isnt None, package.path)
    session

  fun _continue(
    h: TestHelper,
    message: String,
    session: CompileSession,
    limit: PassId,
    fails: PassId,
    errors_before: USize)
    : USize
  =>
    """
    Continue once, and return the number of errors. The first failure is the
    only time that it changes.
    """
    let context: String = message + ", limit " + limit().string()
    h.assert_eq[Bool](limit() < fails(), session.continue_to(limit), context)
    let errors = session.errors()
    if (errors_before == 0) and (limit() >= fails()) then
      let first = try errors(0)?.msg else "no error" end
      h.assert_true(first.contains(message), context + ": " + first)
    else
      h.assert_eq[USize](errors_before, errors.size(), context)
    end
    errors.size()
