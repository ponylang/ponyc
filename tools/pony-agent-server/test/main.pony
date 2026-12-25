use "pony_test"
use "files"
use "json"
use "pony_compiler"
use ".."

actor \nodoc\ Main is TestList
  new create(env: Env) =>
    PonyTest(env, this)

  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(_InspectTypeTest)
    test(_InspectDefinitionTest)
    test(_InspectEnclosingTest)
    test(_InspectRecoverTest)
    test(_InspectSendableTest)
    test(_InspectErrorTest)
    test(_ScopeBasicTest)
    test(_ScopeRecoverTest)
    test(_ScopeErrorTest)
    test(_ScopeInheritedMethodTypeParamTest)
    test(_ScopeLiteralFieldsTest)
    test(_ScopeFieldInitialiserTest)
    test(_ScopeRecoverReasonsTest)
    test(_ScopeNarrowingTest)
    test(_ScopeRecoverFieldsTest)
    test(_InspectAddedNodesTest)
    test(_InspectResolvedTypeTest)
    test(_ScopeUsesTest)
    test(_InspectFieldInitialiserTest)
    test(_InspectMatchCaptureTest)
    test(_ExportsBasicTest)
    test(_ExportsPrivateFilterTest)
    test(_ExportsDocstringTest)
    test(_ExportsBuiltinTest)
    test(_ExportsErrorTest)
    test(_CapSubtypingBasicTest)
    test(_CapSubtypingEphemeralTest)
    test(_CapSubtypingInvalidTest)
    test(_MethodEnumeratorOwnTest)
    test(_MethodEnumeratorInheritedTest)
    test(_MethodEnumeratorParamsTest)
    test(_MethodEnumeratorSynthesizedParamsTest)
    test(_MethodEnumeratorCallableAtTest)
    test(_TypeAPIFromTypeTest)
    test(_TypeAPIFromPositionTest)
    test(_TypeAPIConstructorsTest)
    test(_TypeAPITraitsTest)
    test(_TypeAPIUnionTest)
    test(_TypeAPIUnionDivergentTest)
    test(_TypeAPIViewpointTest)
    test(_TypeAPIViewpointPositionTest)
    test(_TypeAPIEphemeralTest)
    test(_TypeAPIRecoveryTest)
    test(_TypeAPIRecoveryByNameTest)
    test(_TypeAPIRecoveryUnionTest)
    test(_TypeAPIUnionReceiverTest)
    test(_TypeAPIRecoveryJSONTest)
    test(_TypeAPIGenericTest)
    test(_TypeAPIErrorTest)
    test(_CheckCompatibleTest)
    test(_CheckIncompatibleTest)
    test(_CheckCapMismatchTest)
    test(_CheckSuggestionsTest)
    test(_CheckErrorTest)
    test(_ImplementorsNominalTest)
    test(_ImplementorsInheritedLiteralTest)
    test(_ImplementorsStructuralTest)
    test(_ImplementorsIntersectionProvidesTest)
    test(_ImplementorsPrivateFilterTest)
    test(_ImplementorsPackagesTest)
    test(_ImplementorsErrorTest)

class \nodoc\ iso _InspectTypeTest is UnitTest
  fun name(): String => "inspect/type"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let fixture_file = _FixtureHelper.fixture_path(h)

    // collector at line 70: collector.add("one")
    match \exhaustive\ InspectQuery(session, fixture_file, 70, 5)
    | let r: InspectResult val =>
      h.assert_eq[String val]("Collector ref", r.type_string)
    | let err: String val =>
      h.fail("inspect at 70:5 failed: " + err)
    end

    // worker at line 74: let worker = Worker("w1")
    match \exhaustive\ InspectQuery(session, fixture_file, 74, 5)
    | let r: InspectResult val =>
      h.assert_eq[String val]("Worker tag", r.type_string)
    | let err: String val =>
      h.fail("inspect at 74:5 failed: " + err)
    end

    // box_str at line 77: let box_str = GenericBox[String]("hello")
    match \exhaustive\ InspectQuery(session, fixture_file, 77, 5)
    | let r: InspectResult val =>
      h.assert_eq[String val](
        "GenericBox[String val] ref", r.type_string)
    | let err: String val =>
      h.fail("inspect at 77:5 failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _InspectDefinitionTest is UnitTest
  fun name(): String => "inspect/definition"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let fixture_file = _FixtureHelper.fixture_path(h)

    match \exhaustive\ InspectQuery(session, fixture_file, 70, 5)
    | let r: InspectResult val =>
      match \exhaustive\ r.definition_kind
      | let k: String val =>
        h.assert_eq[String val]("TK_LET", k)
      | None =>
        h.fail("expected definition_kind 'tk_let', got None")
      end
    | let err: String val =>
      h.fail("inspect at 70:5 failed: " + err)
    end

    // The compiler stores a capability set without a type as a type of its own.
    // That one isn't shown.
    match \exhaustive\ InspectQuery(session, fixture_file, 615, 28)
    | let r: InspectResult val =>
      h.assert_eq[String]("#send", r.type_string)
      match r.definition_kind
      | let k: String val => h.fail("#send has a definition: " + k)
      end
    | let err: String val =>
      h.fail("inspect at 615:28 failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _InspectEnclosingTest is UnitTest
  fun name(): String => "inspect/enclosing"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let fixture_file = _FixtureHelper.fixture_path(h)

    // _items.push(item) inside Collector.add at line 16
    match \exhaustive\ InspectQuery(session, fixture_file, 16, 5)
    | let r: InspectResult val =>
      match \exhaustive\ r.enclosing_method
      | let m: String val =>
        h.assert_eq[String val]("add", m)
      | None =>
        h.fail("expected enclosing method 'add', got None")
      end

      match \exhaustive\ r.enclosing_type
      | let t: String val =>
        h.assert_eq[String val]("Collector", t)
      | None =>
        h.fail("expected enclosing type 'Collector', got None")
      end

      match \exhaustive\ r.enclosing_receiver_cap
      | let c: String val =>
        h.assert_eq[String val]("ref", c)
      | None =>
        h.fail("expected enclosing receiver cap 'ref', got None")
      end
    | let err: String val =>
      h.fail("inspect at 16:5 failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _InspectRecoverTest is UnitTest
  fun name(): String => "inspect/recover"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let fixture_file = _FixtureHelper.fixture_path(h)

    // Inside Helpers.make_val_string recover block, line 36
    match \exhaustive\ InspectQuery(session, fixture_file, 36, 7)
    | let r: InspectResult val =>
      h.assert_true(
        r.in_recover,
        "expected in_recover=true inside recover block")
    | let err: String val =>
      h.fail("inspect at 36:7 failed: " + err)
    end

    // Outside recover, line 70 (Main.create body)
    match \exhaustive\ InspectQuery(session, fixture_file, 70, 5)
    | let r: InspectResult val =>
      h.assert_false(
        r.in_recover,
        "expected in_recover=false outside recover block")
    | let err: String val =>
      h.fail("inspect at 70:5 failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _InspectSendableTest is UnitTest
  fun name(): String => "inspect/sendable"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let fixture_file = _FixtureHelper.fixture_path(h)

    // helpers_result = Helpers.make_val_string() — String val, sendable
    match \exhaustive\ InspectQuery(session, fixture_file, 79, 5)
    | let r: InspectResult val =>
      h.assert_true(
        r.sendable,
        "expected sendable=true for val type, got type: " + r.type_string)
    | let err: String val =>
      h.fail("inspect at 79:5 failed: " + err)
    end

    // collector is Collector ref — not sendable
    match \exhaustive\ InspectQuery(session, fixture_file, 70, 5)
    | let r: InspectResult val =>
      h.assert_false(
        r.sendable,
        "expected sendable=false for ref type, got type: " + r.type_string)
    | let err: String val =>
      h.fail("inspect at 70:5 failed: " + err)
    end

    // worker is Worker tag — sendable
    match \exhaustive\ InspectQuery(session, fixture_file, 74, 5)
    | let r: InspectResult val =>
      h.assert_true(
        r.sendable,
        "expected sendable=true for tag type, got type: " + r.type_string)
    | let err: String val =>
      h.fail("inspect at 74:5 failed: " + err)
    end

    // `=` in `let worker = Worker("w1")` — nothing uses the value of the
    // assignment, so its type has no capability
    match \exhaustive\ InspectQuery(session, fixture_file, 74, 16)
    | let r: InspectResult val =>
      h.assert_eq[String val]("TK_ASSIGN", r.node_kind)
      h.assert_false(
        r.sendable,
        "expected sendable=false for unused value, got type: " + r.type_string)
    | let err: String val =>
      h.fail("inspect at 74:16 failed: " + err)
    end

    // iso_string is String iso — sendable
    match \exhaustive\ InspectQuery(session, fixture_file, 80, 5)
    | let r: InspectResult val =>
      h.assert_true(
        r.sendable,
        "expected sendable=true for iso type, got type: " + r.type_string)
    | let err: String val =>
      h.fail("inspect at 80:5 failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _InspectErrorTest is UnitTest
  fun name(): String => "inspect/error"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    match \exhaustive\ InspectQuery(session, "/nonexistent.pony", 1, 1)
    | let _: InspectResult val =>
      h.fail("expected error for nonexistent file, got result")
    | let err: String val =>
      h.assert_true(
        err.contains("not found"),
        "error should mention 'not found': " + err)
    end

    let fixture_file = _FixtureHelper.fixture_path(h)
    match \exhaustive\ InspectQuery(session, fixture_file, 9999, 1)
    | let _: InspectResult val =>
      h.fail("expected error for invalid position, got result")
    | let err: String val =>
      h.assert_true(
        err.contains("no AST node"),
        "error should mention 'no AST node': " + err)
    end

    session.dispose()

class \nodoc\ iso _ScopeBasicTest is UnitTest
  fun name(): String => "scope/basic"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let fixture_file = _FixtureHelper.fixture_path(h)

    // collector.add("one") at line 70 inside Main.create
    match \exhaustive\ ScopeQuery(session, fixture_file, 70, 5)
    | let result: ScopeResult val =>
      h.assert_false(
        result.in_recover,
        "expected in_recover=false in Main.create")

      match \exhaustive\ _FixtureHelper.find_scope_entry(result, "collector")
      | let e: ScopeEntry val =>
        h.assert_eq[String val]("local", e.kind)
        h.assert_eq[String val]("Collector ref", e.type_string)
        h.assert_true(e.accessible, "collector should be accessible")
      | None =>
        h.fail("expected 'collector' in scope")
      end

      match \exhaustive\ _FixtureHelper.find_scope_entry(result, "env")
      | let e: ScopeEntry val =>
        h.assert_eq[String val]("parameter", e.kind)
        h.assert_eq[String val]("Env val", e.type_string)
        h.assert_true(e.accessible, "env should be accessible")
      | None =>
        h.fail("expected 'env' in scope")
      end

      match \exhaustive\ _FixtureHelper.find_scope_entry(result, "create")
      | let e: ScopeEntry val =>
        h.assert_eq[String val]("method", e.kind)
      | None =>
        h.fail("expected 'create' in scope")
      end

      match \exhaustive\ _FixtureHelper.find_scope_entry(result, "Collector")
      | let e: ScopeEntry val =>
        h.assert_eq[String val]("type", e.kind)
      | None =>
        h.fail("expected 'Collector' in scope")
      end
    | let err: String val =>
      h.fail("scope at 70:5 failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ScopeRecoverTest is UnitTest
  fun name(): String => "scope/recover"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let fixture_file = _FixtureHelper.fixture_path(h)

    // inner_local.string() at line 164 inside ScopeFixture.scope_test
    // recover block
    match \exhaustive\ ScopeQuery(session, fixture_file, 164, 7)
    | let result: ScopeResult val =>
      h.assert_true(
        result.in_recover,
        "expected in_recover=true inside recover block")

      // inner_local is defined inside the recover — accessible
      match \exhaustive\ _FixtureHelper.find_scope_entry(result, "inner_local")
      | let e: ScopeEntry val =>
        h.assert_eq[String val]("local", e.kind)
        h.assert_true(
          e.accessible,
          "inner_local should be accessible inside recover")
      | None =>
        h.fail("expected 'inner_local' in scope")
      end

      // outer_val is String val — sendable, so accessible
      match \exhaustive\ _FixtureHelper.find_scope_entry(result, "outer_val")
      | let e: ScopeEntry val =>
        h.assert_eq[String val]("local", e.kind)
        h.assert_eq[String val]("String val", e.type_string)
        h.assert_true(
          e.accessible,
          "outer_val (val) should be accessible in recover")
      | None =>
        h.fail("expected 'outer_val' in scope")
      end

      // outer_ref is String ref — not sendable, so inaccessible
      match \exhaustive\ _FixtureHelper.find_scope_entry(result, "outer_ref")
      | let e: ScopeEntry val =>
        h.assert_eq[String val]("local", e.kind)
        h.assert_eq[String val]("String ref", e.type_string)
        h.assert_false(
          e.accessible,
          "outer_ref (ref) should not be accessible in recover")
        match \exhaustive\ e.reason
        | let r: String val =>
          h.assert_true(
            r.contains("ref not accessible"),
            "reason should explain inaccessibility: " + r)
        | None =>
          h.fail("expected a reason for inaccessible outer_ref")
        end
      | None =>
        h.fail("expected 'outer_ref' in scope")
      end

      // _val_field is a field with a `val` type — sendable, so accessible
      match \exhaustive\ _FixtureHelper.find_scope_entry(result, "_val_field")
      | let e: ScopeEntry val =>
        h.assert_eq[String val]("field", e.kind)
        h.assert_true(
          e.accessible,
          "_val_field should be accessible in recover")
      | None =>
        h.fail("expected '_val_field' in scope")
      end
    | let err: String val =>
      h.fail("scope at 164:7 failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ScopeErrorTest is UnitTest
  fun name(): String => "scope/error"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    match \exhaustive\ ScopeQuery(session, "/nonexistent.pony", 1, 1)
    | let _: ScopeResult val =>
      h.fail("expected error for nonexistent file, got result")
    | let err: String val =>
      h.assert_true(
        err.contains("not found"),
        "error should mention 'not found': " + err)
    end

    let fixture_file = _FixtureHelper.fixture_path(h)
    match \exhaustive\ ScopeQuery(session, fixture_file, 9999, 1)
    | let _: ScopeResult val =>
      h.fail("expected error for invalid position, got result")
    | let err: String val =>
      h.assert_true(
        err.contains("no AST node"),
        "error should mention 'no AST node': " + err)
    end

    session.dispose()

class \nodoc\ iso _ScopeFieldInitialiserTest is UnitTest
  """
  The names of the class are in scope in the initialiser of a field. The
  parameters and type parameters of the constructors that it's copied into
  aren't. They are in scope in the constructor that declares them.
  """
  fun name(): String => "scope/field_initialiser"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // `first` in `let second: U64 = first`
    _check(
      h,
      session,
      267,
      21,
      [ ("first", "field"); ("A", "typeparam")
        ("create", "method"); ("other", "method"); ("Collector", "type") ],
      ["arg"; "a"; "Bar"])
    // `arg` in the constructor with a guard, which has its own `A`
    _check(
      h,
      session,
      273,
      22,
      [ ("arg", "parameter"); ("a", "parameter"); ("Bar", "typeparam")
        ("A", "typeparam"); ("first", "field"); ("in_guarded", "local") ],
      [])
    // `arg` in the constructor `other`
    _check(
      h,
      session,
      276,
      20,
      [("arg", "parameter"); ("A", "typeparam"); ("first", "field")],
      ["a"; "Bar"])

    session.dispose()

  fun _check(
    h: TestHelper,
    session: CompileSession,
    line: USize,
    column: USize,
    present: Array[(String, String)],
    absent: Array[String])
  =>
    let place: String = " at line " + line.string()
    match \exhaustive\ ScopeQuery(
      session, _FixtureHelper.fixture_path(h), line, column)
    | let result: ScopeResult val =>
      for (entry_name, kind) in present.values() do
        var found: USize = 0
        for entry in result.entries.values() do
          if entry.name == entry_name then
            found = found + 1
            h.assert_eq[String val](kind, entry.kind, entry_name + place)
          end
        end
        h.assert_eq[USize](1, found, entry_name + place)
      end
      for entry in result.entries.values() do
        // The path of a package would have the kind `other`.
        h.assert_ne[String val]("other", entry.kind, entry.name + place)
        for entry_name in absent.values() do
          h.assert_ne[String val](entry_name, entry.name, "in scope" + place)
        end
      end
    | let err: String val =>
      h.fail("scope failed" + place + ": " + err)
    end

class \nodoc\ iso _ScopeNarrowingTest is UnitTest
  """
  In a `recover` block in an `iftype` that makes the type sendable, a parameter
  and a local are accessible. In the `else` of that `iftype`, they aren't.
  """
  fun name(): String => "scope/iftype_narrowing"

  fun apply(h: TestHelper) =>
    (let session, _) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    let file = _FixtureHelper.fixture_path(h)
    let cases =
      [ as (USize, USize, Bool, String):
        // `iftype` in the `recover` block, `then` and `else`
        (374, 9, true, "A #any")
        (376, 9, false, "A #any")
        // The guard of a method also changes the type in the definition.
        (383, 7, true, "A val")
        // a `match` capture from outside of the `iftype`
        (392, 11, true, "A #any")
        // `recover` block in the `iftype`, `then` and `else`
        (401, 9, true, "A #any")
        (405, 9, false, "A #any") ]
    for (line, column, accessible, type_name) in cases.values() do
      match \exhaustive\ ScopeQuery(session, file, line, column)
      | let result: ScopeResult val =>
        h.assert_true(result.in_recover, "line " + line.string())
        for name' in ["parameter"; "local"].values() do
          let at: String = name' + " at line " + line.string()
          match \exhaustive\ _FixtureHelper.find_scope_entry(result, name')
          | let e: ScopeEntry val =>
            h.assert_eq[Bool](accessible, e.accessible, at)
            if name' == "parameter" then
              h.assert_eq[String](type_name, e.type_string, at)
            end
          | None => h.fail("no " + at)
          end
        end
      | let err: String val =>
        h.fail("scope at line " + line.string() + " failed: " + err)
      end
    end

    session.dispose()

class \nodoc\ iso _InspectAddedNodesTest is UnitTest
  """
  The compiler adds the types that it infers for a local variable and for an
  array literal, a capture for `as`, and an assignment for the variable of a
  `for` or a `with` and for an array literal. A position gives the code that's
  written there.
  """
  fun name(): String => "inspect/added_nodes"

  fun apply(h: TestHelper) =>
    (let session, _) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // (line, column, node, type, in a `recover` block, method)
    let cases =
      [ as (USize, USize, String, String, Bool, String):
        (417, 17, "TK_FLETREF", "this->TypeApiTarget ref", false, "inferred")
        (419, 28, "TK_TRUE", "Bool val", true, "inferred")
        (420, 17, "TK_FLETREF", "this->TypeApiTarget ref", false, "inferred")
        (422, 25, "TK_FLETREF", "this->TypeApiTarget ref", false, "inferred")
        (423, 30, "TK_FALSE", "Bool val", true, "inferred")
        (426, 27, "TK_NOMINAL", "TypeApiTarget box", false, "take")
        (430, 15, "TK_NOMINAL", "TypeApiTarget ref", false, "as_type")
        (431, 27, "TK_NOMINAL", "TypeApiTarget ref", false, "as_type")
        // The variables of a `for` and a `with`, and an array literal
        (524, 9, "TK_LET", "String val", false, "loops")
        (527, 10, "TK_LET", "U8 val", false, "loops")
        (527, 17, "TK_LET", "String val", false, "loops")
        (530, 10, "TK_LET", "InspectGuard ref", false, "loops")
        ( 533, 17, "TK_SEQ"
        , "Array[Array[String val] ref] ref", false, "loops" )
        // A `dispose` that is in the source
        (541, 32, "TK_FUNREF", "None val", false, "apply")
        // The `as` in an array, the iterators of a `for`, a tuple in a `with`,
        // and the keyword `for`
        (534, 18, "TK_SEQ", "Array[U8 val] ref", false, "loops")
        (535, 27, "TK_PARAMREF", "Array[String val] ref", false, "loops")
        ( 535, 41, "TK_PARAMREF", "Array[(U8 val, String val)] ref"
        , false, "loops" )
        (538, 11, "TK_LET", "InspectGuard ref", false, "loops")
        ( 524, 5, "TK_WHILE", "(USize val | None val^)"
        , false, "loops" ) ]
    let file = _FixtureHelper.fixture_path(h)
    for (line, column, kind, type_name, in_recover, method) in cases.values() do
      let at: String = line.string() + ":" + column.string()
      match \exhaustive\ InspectQuery(session, file, line, column)
      | let r: InspectResult val =>
        h.assert_eq[String](kind, r.node_kind, at)
        h.assert_eq[String](type_name, r.type_string, at)
        h.assert_eq[Bool](in_recover, r.in_recover, at)
        match \exhaustive\ r.enclosing_method
        | let method': String => h.assert_eq[String](method, method', at)
        | None => h.fail("no method at " + at)
        end
      | let err: String val =>
        h.fail("inspect failed at " + at + ": " + err)
      end
    end

    // The alias of a tuple has a capture for each element. None of them is the
    // type that's written here.
    match InspectQuery(session, file, 433, 15)
    | let r: InspectResult val =>
      h.fail("inspect gives the type " + r.type_string)
    end

    session.dispose()

class \nodoc\ iso _InspectResolvedTypeTest is UnitTest
  """
  The type of a local variable is the one that the compiler has at the position,
  and `declared_type` is the one from the definition.
  """
  fun name(): String => "inspect/resolved_type"

  fun apply(h: TestHelper) =>
    (let session, _) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    let file = _FixtureHelper.fixture_path(h)
    // A `let` and a `var` in an `iftype`
    for (line, column) in [as (USize, USize): (439, 15); (440, 7)].values() do
      let at: String = line.string() + ":" + column.string()
      match \exhaustive\ InspectQuery(session, file, line, column)
      | let r: InspectResult val =>
        h.assert_eq[String]("A val", r.type_string, at)
        h.assert_true(r.sendable, at)
        match \exhaustive\ r.declared_type
        | let declared: String => h.assert_eq[String]("A #any", declared, at)
        | None => h.fail("no declared type at " + at)
        end
      | let err: String val =>
        h.fail("inspect failed at " + at + ": " + err)
      end
    end

    // A viewpoint that is written in the source
    match \exhaustive\ InspectQuery(session, file, 443, 26)
    | let r: InspectResult val =>
      h.assert_eq[String]("this->TypeApiTarget ref", r.type_string)
    | let err: String val =>
      h.fail("inspect failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ScopeRecoverFieldsTest is UnitTest
  """
  In a `recover` block, you can use a field if its type is sendable, or if
  `this` is. Some places don't have a `this` that you can read a field through.
  """
  fun name(): String => "scope/recover_fields"

  fun apply(h: TestHelper) =>
    (let session, _) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    let sendable =
      "iso_field val_field tag_field int_field alias_field pointer_field " +
        "union_field"
    let all =
      "iso_field trn_field ref_field val_field box_field tag_field " +
        "int_field alias_field pointer_field box_int_field union_field"
    // (line, column, fields that you can use)
    let cases =
      [ as (USize, USize, String):
        // `new` and `new val`
        (460, 30, sendable)
        (463, 34, sendable)
        // `fun box`, `fun ref` and `fun trn`
        (466, 31, sendable)
        (469, 31, sendable)
        (472, 31, sendable)
        // `fun val` and `fun iso`
        (475, 31, all)
        (482, 31, all)
        // `fun tag`, `fun @`, and a default argument
        (485, 31, "")
        (488, 32, "")
        (490, 45, "")
        // The `_final` of a class
        (494, 32, "int_field alias_field pointer_field")
        // An actor's constructor, behavior and `_final`
        (503, 30, "val_field")
        (506, 29, "val_field")
        (509, 32, "val_field")
        // The `then` and the `else` of an `iftype`
        (517, 33, "generic_field")
        (519, 33, "") ]
    let file = _FixtureHelper.fixture_path(h)
    for (line, column, expected) in cases.values() do
      match \exhaustive\ ScopeQuery(session, file, line, column)
      | let result: ScopeResult val =>
        let at: String = "line " + line.string()
        h.assert_true(result.in_recover, at)
        let usable = Array[String]
        for name' in (all + " generic_field").split(" ").values() do
          match _FixtureHelper.find_scope_entry(result, name')
          | let e: ScopeEntry val =>
            if e.accessible then usable.push(name') end
          end
        end
        h.assert_eq[String](expected, " ".join(usable.values()), at)
      | let err: String val =>
        h.fail("scope failed: " + err)
      end
    end

    // (line, column, field, why you can't use it)
    let reasons =
      [ as (USize, USize, String, String):
        ( 466, 31, "ref_field"
        , "ref not accessible in recover block" )
        ( 485, 31, "val_field"
        , "this is tag in recover block" )
        ( 488, 32, "val_field"
        , "a bare method has no this" )
        ( 490, 45, "val_field"
        , "a default argument can't use this" )
        ( 494, 32, "val_field"
        , "a class's _final can't read this field" )
        ( 494, 32, "union_field"
        , "a class's _final can't read this field" )
        ( 494, 32, "box_int_field"
        , "box not accessible in recover block" )
        ( 519, 33, "generic_field"
        , "#any not accessible in recover block" )
        ( 478, 36, "first"
        , "box not accessible in recover block" ) ]
    for (line, column, name', reason) in reasons.values() do
      let at: String = name' + " at line " + line.string()
      match ScopeQuery(session, file, line, column)
      | let result: ScopeResult val =>
        match _FixtureHelper.find_scope_entry(result, name')
        | let e: ScopeEntry val =>
          h.assert_false(e.accessible, at)
          h.assert_eq[String](reason, try e.reason as String else "" end, at)
        else
          h.fail("no " + at)
        end
      end
    end

    session.dispose()

class \nodoc\ iso _ScopeRecoverReasonsTest is UnitTest
  """
  The reason that a parameter or a local can't be used in a recover block has
  the capability of its type, if the type has one of its own.
  """
  fun name(): String => "scope/recover_reasons"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    match \exhaustive\ ScopeQuery(
      session, _FixtureHelper.fixture_path(h), 300, 38)
    | let result: ScopeResult val =>
      for (entry_name, reason) in
        [ ("single", "ref not accessible in recover block")
          ("alias", "ref not accessible in recover block")
          ("param", "ref not accessible in recover block")
          ("any_param", "#any not accessible in recover block")
          ("capture", "ref not accessible in recover block")
          ("bare_alias", "not accessible in recover block")
          ("union", "not accessible in recover block")
          ("union_alias", "not accessible in recover block")
          ("pair", "not accessible in recover block")
          ("view", "not accessible in recover block")
        ].values()
      do
        match _FixtureHelper.find_scope_entry(result, entry_name)
        | let entry: ScopeEntry val =>
          h.assert_eq[String val](
            if entry_name == "capture" then "local" else "parameter" end,
            entry.kind,
            entry_name)
          if entry_name == "capture" then
            h.assert_eq[String val]("ScopeLiteralCell ref", entry.type_string)
          end
          h.assert_false(entry.accessible, entry_name)
          match entry.reason
          | let r: String val => h.assert_eq[String val](reason, r, entry_name)
          else
            h.fail("no reason for " + entry_name)
          end
        else
          h.fail("expected '" + entry_name + "' in scope")
        end
      end

      // A capture can be used if it's sendable, or if it's in the block itself.
      for (entry_name, type_string) in
        [("number", "U8 val"); ("inner", "String ref")].values()
      do
        match _FixtureHelper.find_scope_entry(result, entry_name)
        | let entry: ScopeEntry val =>
          h.assert_true(entry.accessible, entry_name)
          h.assert_eq[String val]("local", entry.kind, entry_name)
          h.assert_eq[String val](type_string, entry.type_string, entry_name)
        else
          h.fail("expected '" + entry_name + "' in scope")
        end
      end
    | let err: String val =>
      h.fail("scope failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ScopeUsesTest is UnitTest
  """
  The alias of a package and a C function are in scope as `other`. No name is
  listed twice, although the compiler puts the function in two scopes here.
  """
  fun name(): String => "scope/uses"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let file =
      Path.join(Path.dir(_FixtureHelper.fixture_path(h)), "uses.pony")

    // `in_clause`
    match \exhaustive\ ScopeQuery(session, file, 9, 11)
    | let result: ScopeResult val =>
      for used in ["c"; "@getpid"].values() do
        match _FixtureHelper.find_scope_entry(result, used)
        | let entry: ScopeEntry val =>
          h.assert_eq[String val]("other", entry.kind, used)
        else
          h.fail("expected '" + used + "' in scope")
        end
      end
      for entry in result.entries.values() do
        var found: USize = 0
        for other in result.entries.values() do
          if other.name == entry.name then found = found + 1 end
        end
        h.assert_eq[USize](1, found, entry.name)
      end
    | let err: String val =>
      h.fail("scope failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _InspectMatchCaptureTest is UnitTest
  """
  The definition of a variable that a `match` case captures has its type.
  """
  fun name(): String => "inspect/match_capture"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // `inner` in `inner.size()`
    match \exhaustive\ InspectQuery(
      session, _FixtureHelper.fixture_path(h), 300, 38)
    | let r: InspectResult val =>
      h.assert_eq[String val]("String ref", r.type_string)
      h.assert_eq[String val](
        "TK_MATCH_CAPTURE", try r.definition_kind as String val else "" end)
      h.assert_eq[String val](
        "String ref", try r.declared_type as String val else "" end)
    | let err: String val =>
      h.fail("inspect failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _InspectFieldInitialiserTest is UnitTest
  """
  No method encloses the initialiser of a class's field, although the compiler
  copies it into the constructors. The initialiser of a field of an object
  literal that isn't an actor is in the method that has the literal.
  """
  fun name(): String => "inspect/field_initialiser"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    for (line, column, type_name, method, receiver_cap) in
      [ as (USize, USize, String, String, String):
        (267, 21, "ScopeInitialiser", "", "")
        (276, 20, "ScopeInitialiser", "other", "ref")
        // `a` in `recover val a + 1 end`
        (260, 32, "ScopeLiteralFields", "demo", "box")
      ].values()
    do
      let place: String = "line " + line.string()
      match \exhaustive\ InspectQuery(
        session, _FixtureHelper.fixture_path(h), line, column)
      | let r: InspectResult val =>
        h.assert_eq[String val](
          method, try r.enclosing_method as String val else "" end, place)
        h.assert_eq[String val](
          receiver_cap,
          try r.enclosing_receiver_cap as String val else "" end,
          place)
        h.assert_eq[String val](
          type_name, try r.enclosing_type as String val else "" end, place)
      | let err: String val =>
        h.fail("inspect failed at " + place + ": " + err)
      end
    end

    session.dispose()

class \nodoc\ iso _ExportsBasicTest is UnitTest
  fun name(): String => "exports/basic"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    let fixture_dir =
      Path.dir(Path.join(Path.dir(__loc.file()), "fixture/main.pony"))
    match \exhaustive\ ExportsQuery(session, fixture_dir)
    | let result: ExportsResult val =>
      h.assert_true(
        result.entries.size() > 0,
        "expected at least one export")
      h.assert_true(
        result.module_path.size() > 0,
        "expected non-empty module_path")

      match \exhaustive\ _FixtureHelper.find_export(result, "Collector")
      | let e: ExportEntry val =>
        h.assert_eq[String val]("class", e.kind)
      | None =>
        h.fail("expected 'Collector' in exports")
      end

      match \exhaustive\ _FixtureHelper.find_export(result, "Worker")
      | let e: ExportEntry val =>
        h.assert_eq[String val]("actor", e.kind)
      | None =>
        h.fail("expected 'Worker' in exports")
      end

      match \exhaustive\ _FixtureHelper.find_export(result, "Helpers")
      | let e: ExportEntry val =>
        h.assert_eq[String val]("primitive", e.kind)
      | None =>
        h.fail("expected 'Helpers' in exports")
      end

      match \exhaustive\ _FixtureHelper.find_export(result, "Describable")
      | let e: ExportEntry val =>
        h.assert_eq[String val]("trait", e.kind)
      | None =>
        h.fail("expected 'Describable' in exports")
      end

      match \exhaustive\ _FixtureHelper.find_export(result, "Countable")
      | let e: ExportEntry val =>
        h.assert_eq[String val]("interface", e.kind)
      | None =>
        h.fail("expected 'Countable' in exports")
      end

      match \exhaustive\ _FixtureHelper.find_export(result, "StringOrNone")
      | let e: ExportEntry val =>
        h.assert_eq[String val]("type_alias", e.kind)
      | None =>
        h.fail("expected 'StringOrNone' in exports")
      end

      match \exhaustive\ _FixtureHelper.find_export(result, "ExportStruct")
      | let e: ExportEntry val =>
        h.assert_eq[String val]("struct", e.kind)
      | None =>
        h.fail("expected 'ExportStruct' in exports")
      end

      // Verify sorted order
      var prev_name: String val = ""
      for entry in result.entries.values() do
        h.assert_true(
          entry.name >= prev_name,
          "entries not sorted: '" + prev_name +
            "' before '" + entry.name + "'")
        prev_name = entry.name
      end
    | let err: String val =>
      h.fail("exports query failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ExportsPrivateFilterTest is UnitTest
  """
  Private types aren't exported, and neither are the types that the compiler
  makes for the object literals in the fixture.
  """
  fun name(): String => "exports/private_filter"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    let fixture_dir =
      Path.dir(Path.join(Path.dir(__loc.file()), "fixture/main.pony"))
    match \exhaustive\ ExportsQuery(session, fixture_dir)
    | let result: ExportsResult val =>
      match \exhaustive\ _FixtureHelper.find_export(result, "_PrivateHelper")
      | let _: ExportEntry val =>
        h.fail("private type '_PrivateHelper' should not appear in exports")
      | None =>
        h.assert_true(true)
      end
      for entry in result.entries.values() do
        h.assert_false(
          entry.name.at("$"), entry.name + " should not appear in exports")
      end
    | let err: String val =>
      h.fail("exports query failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ExportsDocstringTest is UnitTest
  fun name(): String => "exports/docstring"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    let fixture_dir =
      Path.dir(Path.join(Path.dir(__loc.file()), "fixture/main.pony"))
    match \exhaustive\ ExportsQuery(session, fixture_dir)
    | let result: ExportsResult val =>
      match \exhaustive\ _FixtureHelper.find_export(result, "DocumentedType")
      | let e: ExportEntry val =>
        match \exhaustive\ e.docstring
        | let d: String val =>
          h.assert_true(
            d.contains("docstring for testing"),
            "docstring should contain expected text: " + d)
        | None =>
          h.fail("expected docstring for DocumentedType")
        end
      | None =>
        h.fail("expected 'DocumentedType' in exports")
      end

      // Types without docstrings should have None
      match \exhaustive\ _FixtureHelper.find_export(result, "Collector")
      | let e: ExportEntry val =>
        match \exhaustive\ e.docstring
        | let _: String val =>
          h.fail("Collector should have no docstring")
        | None =>
          h.assert_true(true)
        end
      | None =>
        h.fail("expected 'Collector' in exports")
      end
    | let err: String val =>
      h.fail("exports query failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ExportsBuiltinTest is UnitTest
  fun name(): String => "exports/builtin"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    match \exhaustive\ ExportsQuery(session, "builtin")
    | let result: ExportsResult val =>
      h.assert_true(
        result.entries.size() > 0,
        "builtin should have exports")

      match \exhaustive\ _FixtureHelper.find_export(result, "String")
      | let e: ExportEntry val =>
        h.assert_eq[String val]("class", e.kind)
      | None =>
        h.fail("expected 'String' in builtin exports")
      end

      match \exhaustive\ _FixtureHelper.find_export(result, "None")
      | let e: ExportEntry val =>
        h.assert_eq[String val]("primitive", e.kind)
      | None =>
        h.fail("expected 'None' in builtin exports")
      end
    | let err: String val =>
      h.fail("exports for 'builtin' failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ExportsErrorTest is UnitTest
  fun name(): String => "exports/error"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    match \exhaustive\ ExportsQuery(session, "nonexistent_module_xyz")
    | let _: ExportsResult val =>
      h.fail("expected error for nonexistent module, got result")
    | let err: String val =>
      h.assert_true(
        err.contains("not found"),
        "error should mention 'not found': " + err)
    end

    session.dispose()

class \nodoc\ iso _TypeAPIFromTypeTest is UnitTest
  fun name(): String => "type_api/from_type"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // CapMethods at val: box/val/tag callable, ref not callable
    match \exhaustive\ TypeAPIQuery.from_type(session, "CapMethods", "val")
    | let result: TypeAPIResult val =>
      h.assert_eq[String val]("class", result.type_kind)
      h.assert_eq[String val]("CapMethods", result.type_name)

      // read_only (box), immutable_op (val), identity (tag),
      // partial_lookup (box), with_default (box) = 5 callable
      h.assert_eq[USize](5, result.callable.size())
      h.assert_true(
        _FixtureHelper.has_method(result.callable, "read_only"),
        "read_only (box) should be callable at val")
      h.assert_true(
        _FixtureHelper.has_method(result.callable, "immutable_op"),
        "immutable_op (val) should be callable at val")
      h.assert_true(
        _FixtureHelper.has_method(result.callable, "identity"),
        "identity (tag) should be callable at val")

      // mutate (ref) not callable
      h.assert_eq[USize](1, result.not_callable.size())
      h.assert_true(
        _FixtureHelper.has_not_callable(result.not_callable, "mutate"),
        "mutate (ref) should not be callable at val")
    | let err: String val =>
      h.fail("type_api from_type failed: " + err)
    end

    // CapMethods at ref: ref/box/tag callable, val not callable
    match \exhaustive\ TypeAPIQuery.from_type(session, "CapMethods", "ref")
    | let result: TypeAPIResult val =>
      h.assert_eq[USize](5, result.callable.size())
      h.assert_true(
        _FixtureHelper.has_method(result.callable, "mutate"),
        "mutate (ref) should be callable at ref")
      h.assert_true(
        _FixtureHelper.has_method(result.callable, "read_only"),
        "read_only (box) should be callable at ref")

      h.assert_eq[USize](1, result.not_callable.size())
      h.assert_true(
        _FixtureHelper.has_not_callable(result.not_callable, "immutable_op"),
        "immutable_op (val) should not be callable at ref")
    | let err: String val =>
      h.fail("type_api from_type at ref failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _TypeAPIFromPositionTest is UnitTest
  fun name(): String => "type_api/from_position"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let fixture_file = _FixtureHelper.fixture_path(h)

    // collector at line 70 is Collector ref
    match \exhaustive\ TypeAPIQuery.from_position(session, fixture_file, 70, 5)
    | let result: TypeAPIResult val =>
      h.assert_eq[String val]("class", result.type_kind)
      h.assert_true(
        result.type_name.contains("Collector"),
        "type_name should contain Collector: " + result.type_name)

      // At ref: add (ref), size (box), describe (box) all callable
      h.assert_eq[USize](3, result.callable.size())
      h.assert_eq[USize](0, result.not_callable.size())
      h.assert_true(
        _FixtureHelper.has_method(result.callable, "add"),
        "add should be callable at ref")
      h.assert_true(
        _FixtureHelper.has_method(result.callable, "size"),
        "size should be callable at ref")
      h.assert_true(
        _FixtureHelper.has_method(result.callable, "describe"),
        "describe should be callable at ref")
    | let err: String val =>
      h.fail("type_api from_position failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _TypeAPIConstructorsTest is UnitTest
  fun name(): String => "type_api/constructors"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    match \exhaustive\ TypeAPIQuery.from_type(session, "CapMethods", "val")
    | let result: TypeAPIResult val =>
      h.assert_eq[USize](2, result.constructors.size())

      var has_create = false
      var has_from_value = false
      for c in result.constructors.values() do
        h.assert_eq[String val]("new", c.kind)
        if c.name == "create" then has_create = true end
        if c.name == "from_value" then has_from_value = true end
      end
      h.assert_true(has_create, "expected 'create' constructor")
      h.assert_true(has_from_value, "expected 'from_value' constructor")
    | let err: String val =>
      h.fail("type_api constructors failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _TypeAPITraitsTest is UnitTest
  fun name(): String => "type_api/traits"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // Collector is Describable — single trait
    match \exhaustive\ TypeAPIQuery.from_type(session, "Collector", "ref")
    | let result: TypeAPIResult val =>
      h.assert_eq[USize](1, result.traits.size())
      try
        h.assert_true(
          result.traits(0)?.contains("Describable"),
          "trait should contain Describable: " + result.traits(0)?)
      else
        h.fail("error accessing trait")
      end
    | let err: String val =>
      h.fail("type_api traits for Collector failed: " + err)
    end

    // SteppableCollector is (Describable & Steppable) — two traits
    match \exhaustive\ TypeAPIQuery.from_type(
      session, "SteppableCollector", "ref")
    | let result: TypeAPIResult val =>
      h.assert_eq[USize](2, result.traits.size())
      var has_describable = false
      var has_steppable = false
      for t in result.traits.values() do
        if t.contains("Describable") then has_describable = true end
        if t.contains("Steppable") then has_steppable = true end
      end
      h.assert_true(
        has_describable,
        "expected Describable in traits")
      h.assert_true(
        has_steppable,
        "expected Steppable in traits")
    | let err: String val =>
      h.fail("type_api traits for SteppableCollector failed: " + err)
    end

    // Worker (actor) — no provides list
    match \exhaustive\ TypeAPIQuery.from_type(session, "Worker", "tag")
    | let result: TypeAPIResult val =>
      h.assert_eq[String val]("actor", result.type_kind)
      h.assert_eq[USize](0, result.traits.size())
    | let err: String val =>
      h.fail("type_api traits for Worker failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _TypeAPIUnionTest is UnitTest
  fun name(): String => "type_api/union"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let fixture_file = _FixtureHelper.fixture_path(h)

    // union_val.describe() at line 175 — union_val is
    // (Collector ref | SteppableCollector ref)
    match \exhaustive\ TypeAPIQuery.from_position(session, fixture_file, 175, 5)
    | let result: TypeAPIResult val =>
      h.assert_eq[String val]("union", result.type_kind)

      // Both Collector and SteppableCollector have describe()
      // with matching signatures — full signature preserved
      h.assert_eq[USize](1, result.callable.size())
      try
        let m = result.callable(0)?
        h.assert_eq[String val]("describe", m.name)
        h.assert_eq[String val]("fun", m.kind)
        h.assert_eq[String val]("box", m.receiver_cap)
        h.assert_true(
          m.return_type.contains("String"),
          "return type should contain String: " + m.return_type)
        h.assert_eq[USize](0, m.params.size())
        h.assert_true(
          m.source_type.contains(" | "),
          "union method source_type should be the union type")
      else
        h.fail("expected one callable method in union intersection")
      end

      h.assert_false(
        _FixtureHelper.has_method(result.callable, "add"),
        "add should not be in union intersection")
      h.assert_false(
        _FixtureHelper.has_method(result.callable, "size"),
        "size should not be in union intersection")
      h.assert_false(
        _FixtureHelper.has_method(result.callable, "step"),
        "step should not be in union intersection")

      h.assert_eq[USize](0, result.not_callable.size())
      h.assert_eq[USize](0, result.constructors.size())
      h.assert_eq[USize](0, result.traits.size())
    | let err: String val =>
      h.fail("type_api union failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _TypeAPIUnionDivergentTest is UnitTest
  fun name(): String => "type_api/union_divergent"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let fixture_file = _FixtureHelper.fixture_path(h)

    // divergent at line 178 is (DivergentA ref | DivergentB ref)
    match \exhaustive\ TypeAPIQuery.from_position(session, fixture_file, 178, 5)
    | let result: TypeAPIResult val =>
      h.assert_eq[String val]("union", result.type_kind)

      // shared() has matching signatures across branches
      match \exhaustive\ _FixtureHelper.find_method(result.callable, "shared")
      | let m: MethodInfo val =>
        h.assert_eq[String val]("box", m.receiver_cap)
        h.assert_true(
          m.return_type.contains("USize"),
          "shared return type should contain USize: " +
            m.return_type)
        h.assert_eq[USize](0, m.params.size())
      | None =>
        h.fail("expected 'shared' in union callable")
      end

      // info() has divergent signatures (String vs USize return)
      match \exhaustive\ _FixtureHelper.find_method(result.callable, "info")
      | let m: MethodInfo val =>
        h.assert_eq[String val]("", m.receiver_cap)
        h.assert_eq[String val]("", m.return_type)
        h.assert_eq[USize](0, m.params.size())
      | None =>
        h.fail("expected 'info' in union callable")
      end
    | let err: String val =>
      h.fail("type_api union divergent failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _TypeAPIViewpointTest is UnitTest
  fun name(): String => "type_api/viewpoint"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // from_type with a viewpoint-prefixed name strips the prefix
    match \exhaustive\ TypeAPIQuery.from_type(session, "this->Collector", "ref")
    | let result: TypeAPIResult val =>
      h.assert_eq[String val]("class", result.type_kind)
      h.assert_true(
        _FixtureHelper.has_method(result.callable, "add"),
        "Collector should have add method after viewpoint strip")
    | let err: String val =>
      h.fail("type_api viewpoint from_type failed: " + err)
    end

    // Also test stripping a type parameter viewpoint prefix
    match \exhaustive\ TypeAPIQuery.from_type(session, "A->Collector", "ref")
    | let result: TypeAPIResult val =>
      h.assert_eq[String val]("class", result.type_kind)
      h.assert_true(
        _FixtureHelper.has_method(result.callable, "add"),
        "Collector should have add after A-> strip")
    | let err: String val =>
      h.fail("type_api A-> viewpoint from_type failed: " + err)
    end

    // from_position on vp_result (line 181) exercises the
    // tk_arrow handler if the AST produces a viewpoint type
    let fixture_file = _FixtureHelper.fixture_path(h)
    match \exhaustive\ TypeAPIQuery.from_position(
      session, fixture_file, 181, 5)
    | let result: TypeAPIResult val =>
      h.assert_true(
        result.type_name.contains("String"),
        "viewpoint result should resolve to String: " +
          result.type_name)
    | let err: String val =>
      h.fail("type_api viewpoint from_position failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _TypeAPIViewpointPositionTest is UnitTest
  """
  For a position, the methods are the ones that you can call through the
  viewpoint of the expression's type, and the type has the viewpoint.
  """
  fun name(): String => "type_api/viewpoint_position"

  fun apply(h: TestHelper) =>
    (let session, _) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // (line, column, type, callable, not callable)
    let cases =
      [ as (USize, USize, String, String, String):
        (327, 5, "A #read->TypeApiTarget ref", "look", "change")
        (330, 5, "this->A #read->TypeApiTarget ref", "look", "change")
        // `B` can be a `tag`, so you can't read through it.
        (333, 5, "B #any->TypeApiTarget ref", "", "change look")
        (350, 5, "B #any->TypeApiActor ref", "behave", "look")
        (336, 5, "this->TypeApiTarget ref", "look", "change")
        (360, 5, "this->TypeApiTarget ref", "look", "change")
        // In a `fun ref`, the field has no viewpoint.
        (339, 5, "TypeApiTarget ref", "change look", "")
        ( 342
        , 5
        , "(A #read->TypeApiTarget ref | A #read->TypeApiOther ref)"
        , "look"
        , "" )
        ( 347
        , 5
        , "(B #any->TypeApiTarget ref | TypeApiOther ref)"
        , ""
        , "" )
        // The type parameter has another constraint in the `iftype`.
        (365, 7, "A ref->TypeApiTarget ref", "change look", "")
        (367, 5, "A #read->TypeApiTarget ref", "look", "change") ]
    let file = _FixtureHelper.fixture_path(h)
    for (line, column, type_name, callable, not_callable) in cases.values() do
      match \exhaustive\ TypeAPIQuery.from_position(session, file, line, column)
      | let result: TypeAPIResult val =>
        h.assert_eq[String](type_name, result.type_name)
        let names = Array[String]
        for m in result.callable.values() do names.push(m.name) end
        h.assert_eq[String](
          callable, _own_names(names), "callable on " + type_name)
        names.clear()
        for (m, _) in result.not_callable.values() do names.push(m.name) end
        h.assert_eq[String](
          not_callable, _own_names(names), "not callable on " + type_name)
      | let err: String val =>
        h.fail("type_api failed for " + type_name + ": " + err)
      end
    end

    // Why you can't call a method
    for (line, name', reason) in
      [ as (USize, String, String):
        (333, "look", "the left side of the viewpoint can be a tag")
        (336, "change", "box is not a subtype of ref") ].values()
    do
      match \exhaustive\ TypeAPIQuery.from_position(session, file, line, 5)
      | let result: TypeAPIResult val =>
        var found = ""
        for (m, r) in result.not_callable.values() do
          if m.name == name' then found = r end
        end
        h.assert_eq[String](reason, found, name')
      | let err: String val =>
        h.fail("type_api failed: " + err)
      end
    end

    // The query doesn't support a type parameter. It must not answer for the
    // other member of a union.
    for (line, expected) in
      [ as (USize, String):
        (356, "unsupported type kind: TK_TYPEPARAMREF")
        ( 353
        , "unsupported type kind: TK_TYPEPARAMREF in " +
            "(C ref | TypeApiOther ref)" ) ].values()
    do
      match TypeAPIQuery.from_position(session, file, line, 5)
      | let err: String val => h.assert_eq[String](expected, err)
      else
        h.fail("type_api has an answer at line " + line.string())
      end
    end

    session.dispose()

  fun _own_names(names: Array[String]): String =>
    """
    The names that the fixture defines, sorted.
    """
    let own = Array[String]
    for n in ["behave"; "change"; "look"; "only_other"].values() do
      if names.contains(n, {(a, b) => a == b }) then own.push(n) end
    end
    " ".join(own.values())

class \nodoc\ iso _TypeAPIEphemeralTest is UnitTest
  fun name(): String => "type_api/ephemeral"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let fixture_file = _FixtureHelper.fixture_path(h)

    // iso_string at line 80 has type String iso
    match \exhaustive\ TypeAPIQuery.from_position(session, fixture_file, 80, 5)
    | let result: TypeAPIResult val =>
      h.assert_eq[String val]("class", result.type_kind)
      h.assert_true(
        result.type_name.contains("String"),
        "ephemeral result should resolve to String: " +
          result.type_name)
      // At iso cap, only tag methods are callable (non-ephemeral)
      // but auto-recovery makes ref methods callable too when
      // args are sendable — the callable list should be non-empty
      h.assert_true(
        result.callable.size() > 0,
        "String iso should have callable methods")
    | let err: String val =>
      h.fail("type_api ephemeral from_position failed: " + err)
    end

    session.dispose()

primitive \nodoc\ _RecoveryHelper
  fun conditions(methods: Array[MethodInfo val] val): String =>
    """
    One line for each method, in order: its name, then the capabilities that its
    arguments can have, and if you can use its result, where there is a
    condition.
    """
    let lines = Array[String]
    for m in methods.values() do
      let line = String .> append(m.name)
      for (i, param) in m.params.pairs() do
        match try (m.conditions as CallConditions).argument_caps(i)? end
        | let caps: Array[String val] val =>
          line .> append(" ") .> append(param.name) .> append(":")
            .> append(",".join(caps.values()))
        end
      end
      match try (m.conditions as CallConditions).return_usable end
      | let usable: String val =>
        line .> append(" result:") .> append(usable)
      end
      lines.push(line.clone())
    end
    "\n".join(lines.values())

  fun names(methods: Array[(MethodInfo val, String val)] val): String =>
    let result = Array[String]
    for (m, _) in methods.values() do result.push(m.name) end
    " ".join(result.values())

class \nodoc\ iso _TypeAPIRecoveryTest is UnitTest
  """
  A call on an `iso` or a `trn` can recover the receiver.
  """
  fun name(): String => "type_api/recovery"

  fun apply(h: TestHelper) =>
    (let session, _) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let file = _FixtureHelper.fixture_path(h)

    let on_iso =
      """
      no_condition
      takes_ref x:iso^
      takes_val x:iso^,val
      takes_tag x:iso^,iso,val,tag
      takes_iso
      takes_alias x:iso^
      takes_tuple x:iso^,val
      returns_ref result:no
      returns_box result:no
      returns_alias result:no
      returns_view result:no
      box_takes_ref x:iso^
      tag_takes_ref
      bare"""
    let on_trn =
      """
      no_condition
      takes_ref x:iso^,trn^
      takes_val
      takes_tag x:iso^,trn^,iso,val,tag
      takes_iso
      takes_alias x:iso^,trn^
      takes_tuple x:iso^,trn^,val
      returns_ref result:no
      returns_box
      returns_alias result:no
      returns_view
      box_takes_ref
      tag_takes_ref
      bare"""
    let without_conditions =
      """
      no_condition
      takes_ref
      takes_val
      takes_tag
      takes_iso
      takes_alias
      takes_tuple
      returns_ref
      returns_box
      returns_alias
      returns_view
      box_takes_ref
      tag_takes_ref
      bare"""
    let on_ephemeral_iso: String val =
      without_conditions + "\nonly_iso\nonly_trn\nonly_val"
    let on_generic =
      """
      takes_a x:iso^,iso,val,tag
      returns_a x:iso^,val result:depends
      returns_b x:iso^,val"""

    for
      (what, line, column, callable, not_callable) in
        [ as (String, USize, USize, String, String):
          ("an_iso", 603, 5, on_iso, "only_iso only_trn only_val")
          ("a_trn", 603, 13, on_trn, "only_iso only_trn only_val")
          ( "a_ref", 603, 20, without_conditions,
            "only_iso only_trn only_val" )
          ("make_iso()", 604, 13, on_ephemeral_iso, "")
          ("a_generic", 603, 27, on_generic, "")
        ].values()
    do
      match \exhaustive\ TypeAPIQuery.from_position(session, file, line, column)
      | let result: TypeAPIResult val =>
        h.assert_eq[String](
          callable, _RecoveryHelper.conditions(result.callable), what)
        h.assert_eq[String](
          not_callable, _RecoveryHelper.names(result.not_callable), what)
      | let err: String val => h.fail(what + ": " + err)
      end
    end

    session.dispose()

class \nodoc\ iso _TypeAPIRecoveryByNameTest is UnitTest
  """
  By name, the answer is for a variable with the capability.
  """
  fun name(): String => "type_api/recovery_by_name"

  fun apply(h: TestHelper) =>
    (let session, _) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let file = _FixtureHelper.fixture_path(h)

    for (cap, column) in [as (String, USize): ("iso", 5); ("trn", 13)]
      .values()
    do
      match
        ( TypeAPIQuery.from_type(session, "Recovered", cap),
          TypeAPIQuery.from_position(session, file, 603, column) )
      | (let by_name: TypeAPIResult val, let by_position: TypeAPIResult val) =>
        h.assert_eq[String](
          _RecoveryHelper.conditions(by_position.callable),
          _RecoveryHelper.conditions(by_name.callable),
          cap)
        h.assert_eq[String](
          _RecoveryHelper.names(by_position.not_callable),
          _RecoveryHelper.names(by_name.not_callable),
          cap)
        for (method, reason) in by_name.not_callable.values() do
          // A consumed trn is still not an iso.
          h.assert_eq[Bool](
            (cap == "iso") or (method.name != "only_iso"),
            reason.contains("on a consumed value"),
            cap + " " + method.name)
        end
      else
        h.fail("no answer for " + cap)
      end
    end

    session.dispose()

class \nodoc\ iso _TypeAPIRecoveryUnionTest is UnitTest
  """
  The compiler recovers all members of a union or none. A `box` can't recover,
  so nothing can go in or out. The members have different signatures for
  `takes_tag`, and it isn't listed if the call has to recover.
  """
  fun name(): String => "type_api/recovery_union"

  fun apply(h: TestHelper) =>
    (let session, _) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    for
      (what, column, callable) in
        [ as (String, USize, String):
          ( "with_ref", 38,
            "takes_ref x:iso^\nreturns_ref result:no\nbox_takes_ref x:iso^\n" +
              "tag_takes_ref" )
          ( "with_trn", 48,
            "takes_ref x:iso^\nreturns_ref result:no\nbox_takes_ref x:iso^\n" +
              "tag_takes_ref" )
          ("with_box", 58, "tag_takes_ref")
        ].values()
    do
      match \exhaustive\
        TypeAPIQuery.from_position(
          session, _FixtureHelper.fixture_path(h), 603, column)
      | let result: TypeAPIResult val =>
        h.assert_eq[String](
          callable, _RecoveryHelper.conditions(result.callable), what)
      | let err: String val => h.fail(what + ": " + err)
      end
    end

    session.dispose()

class \nodoc\ iso _TypeAPIUnionReceiverTest is UnitTest
  """
  The methods of the members need different receiver capabilities. The call
  needs the one that works for all of them. There is none for `ref` and `val`.
  """
  fun name(): String => "type_api/union_receiver"

  fun apply(h: TestHelper) =>
    (let session, _) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    for
      (what, column, receiver) in
        [ as (String, USize, (String | None)):
          ("ref_and_box", 5, "ref")
          ("box_is_box", 18, None)
          ("ref_and_val", 30, None)
        ].values()
    do
      match \exhaustive\
        TypeAPIQuery.from_position(
          session, _FixtureHelper.fixture_path(h), 613, column)
      | let result: TypeAPIResult val =>
        match
          (receiver, _FixtureHelper.find_method(result.callable, "different"))
        | (let expected: String, let method: MethodInfo val) =>
          h.assert_eq[String](expected, method.receiver_cap, what)
          h.assert_eq[USize](1, method.params.size(), what)
        | (None, None) => None
        else
          h.fail(what)
        end
      | let err: String val => h.fail(what + ": " + err)
      end
    end

    session.dispose()

class \nodoc\ iso _TypeAPIRecoveryJSONTest is UnitTest
  fun name(): String => "type_api/recovery_json"

  fun apply(h: TestHelper) =>
    (let session, _) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    match \exhaustive\ TypeAPIQuery.from_type(session, "Recovered", "iso")
    | let result: TypeAPIResult val =>
      try
        let takes =
          JSONNav(
            (_FixtureHelper.find_method(result.callable, "takes_val")
              as MethodInfo val).to_json())
        let caps = takes("params")(USize(0))("argument_caps")
        h.assert_eq[String]("iso^", caps(USize(0)).as_string()?)
        h.assert_eq[String]("val", caps(USize(1)).as_string()?)
        h.assert_false(takes("return_usable").found())

        let returns =
          JSONNav(
            (_FixtureHelper.find_method(result.callable, "returns_ref")
              as MethodInfo val).to_json())
        h.assert_eq[String]("no", returns("return_usable").as_string()?)

        let without =
          JSONNav(
            (_FixtureHelper.find_method(result.callable, "no_condition")
              as MethodInfo val).to_json())
        h.assert_false(without("params")(USize(0))("argument_caps").found())
        h.assert_false(without("return_usable").found())
      else
        h.fail("a method or a field is missing")
      end
    | let err: String val => h.fail(err)
    end

    session.dispose()

class \nodoc\ iso _TypeAPIGenericTest is UnitTest
  fun name(): String => "type_api/generic"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    match \exhaustive\ TypeAPIQuery.from_type(session, "GenericBox", "ref")
    | let result: TypeAPIResult val =>
      h.assert_eq[String val]("class", result.type_kind)
      h.assert_true(
        _FixtureHelper.has_method(result.callable, "get"),
        "GenericBox should have get method")
    | let err: String val =>
      h.fail("type_api for GenericBox failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _TypeAPIErrorTest is UnitTest
  fun name(): String => "type_api/error"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // Unknown type
    match \exhaustive\ TypeAPIQuery.from_type(session, "NonExistentType", "ref")
    | let _: TypeAPIResult val =>
      h.fail("expected error for unknown type, got result")
    | let err: String val =>
      h.assert_true(
        err.contains("not found"),
        "error should mention 'not found': " + err)
    end

    // Invalid position
    let fixture_file = _FixtureHelper.fixture_path(h)
    match \exhaustive\ TypeAPIQuery.from_position(
      session, fixture_file, 9999, 1)
    | let _: TypeAPIResult val =>
      h.fail("expected error for invalid position, got result")
    | let err: String val =>
      h.assert_true(
        err.contains("no AST node"),
        "error should mention 'no AST node': " + err)
    end

    // Invalid capability
    match \exhaustive\ TypeAPIQuery.from_type(session, "CapMethods", "bogus")
    | let _: TypeAPIResult val =>
      h.fail("expected error for invalid cap, got result")
    | let err: String val =>
      h.assert_true(
        err.contains("invalid capability"),
        "error should mention invalid capability: " + err)
    end

    session.dispose()

class \nodoc\ iso _CheckCompatibleTest is UnitTest
  fun name(): String => "check/compatible"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // Nominal subtyping: Collector ref is Describable ref
    match \exhaustive\ CheckQuery(session, "Collector ref", "Describable ref")
    | let r: CheckResult val =>
      h.assert_true(
        r.compatible,
        "Collector ref should be subtype of Describable ref")
      h.assert_eq[String val]("Collector ref", r.source_type)
      h.assert_eq[String val]("Describable ref", r.target_type)
    | let err: String val =>
      h.fail("check Collector/Describable failed: " + err)
    end

    // Structural subtyping: StructuralCountable ref is Countable ref
    match \exhaustive\ CheckQuery(
      session, "StructuralCountable ref", "Countable ref")
    | let r: CheckResult val =>
      h.assert_true(
        r.compatible,
        "StructuralCountable ref should satisfy Countable ref")
    | let err: String val =>
      h.fail("check StructuralCountable/Countable failed: " + err)
    end

    // Self-subtyping: String val is String val
    match \exhaustive\ CheckQuery(session, "String val", "String val")
    | let r: CheckResult val =>
      h.assert_true(
        r.compatible,
        "String val should be subtype of String val")
    | let err: String val =>
      h.fail("check String val/String val failed: " + err)
    end

    // Default cap: Collector (defaults to ref) is Describable (defaults to ref)
    match \exhaustive\ CheckQuery(session, "Collector", "Describable")
    | let r: CheckResult val =>
      h.assert_true(
        r.compatible,
        "Collector default cap should be subtype of Describable default cap")
      h.assert_true(
        r.source_type.contains("ref"),
        "source should show default cap ref: " + r.source_type)
    | let err: String val =>
      h.fail("check Collector/Describable default cap failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _CheckIncompatibleTest is UnitTest
  fun name(): String => "check/incompatible"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // Collector does not implement Countable
    match \exhaustive\ CheckQuery(session, "Collector ref", "Countable ref")
    | let r: CheckResult val =>
      h.assert_false(
        r.compatible,
        "Collector ref should not be subtype of Countable ref")
      h.assert_true(
        r.reason.size() > 0,
        "reason should be non-empty for incompatible types")
    | let err: String val =>
      h.fail("check Collector/Countable failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _CheckCapMismatchTest is UnitTest
  fun name(): String => "check/cap_mismatch"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // val is not a subtype of ref
    match \exhaustive\ CheckQuery(session, "String val", "String ref")
    | let r: CheckResult val =>
      h.assert_false(
        r.compatible,
        "String val should not be subtype of String ref")
    | let err: String val =>
      h.fail("check String val/ref failed: " + err)
    end

    // ref is a subtype of box
    match \exhaustive\ CheckQuery(session, "CapMethods ref", "CapMethods box")
    | let r: CheckResult val =>
      h.assert_true(
        r.compatible,
        "CapMethods ref should be subtype of CapMethods box")
    | let err: String val =>
      h.fail("check CapMethods ref/box failed: " + err)
    end

    // box is not a subtype of ref
    match \exhaustive\ CheckQuery(session, "CapMethods box", "CapMethods ref")
    | let r: CheckResult val =>
      h.assert_false(
        r.compatible,
        "CapMethods box should not be subtype of CapMethods ref")
    | let err: String val =>
      h.fail("check CapMethods box/ref failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _CheckSuggestionsTest is UnitTest
  fun name(): String => "check/suggestions"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // ref -> val cap mismatch should generate suggestions
    match \exhaustive\ CheckQuery(session, "CapMethods ref", "CapMethods val")
    | let r: CheckResult val =>
      h.assert_false(
        r.compatible,
        "CapMethods ref should not be subtype of CapMethods val")
      h.assert_true(
        r.suggestions.size() > 0,
        "cap mismatch should produce suggestions")
      var has_recover = false
      var has_consume = false
      for s in r.suggestions.values() do
        if s.contains("recover") then has_recover = true end
        if s.contains("consume") then has_consume = true end
      end
      h.assert_true(
        has_recover,
        "suggestions should include recover advice")
      h.assert_true(
        has_consume,
        "suggestions should include consume advice")
    | let err: String val =>
      h.fail("check suggestions failed: " + err)
    end

    // Incompatible types (different types) should get suggestions too
    match \exhaustive\ CheckQuery(session, "Collector ref", "Countable ref")
    | let r: CheckResult val =>
      h.assert_true(
        r.suggestions.size() > 0,
        "incompatible different types should produce suggestions")
    | let err: String val =>
      h.fail("check different-type suggestions failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _CheckErrorTest is UnitTest
  fun name(): String => "check/error"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // Unknown source type
    match \exhaustive\ CheckQuery(session, "NonExistentType ref", "String val")
    | let _: CheckResult val =>
      h.fail("expected error for unknown source type")
    | let err: String val =>
      h.assert_true(
        err.contains("not found"),
        "error should mention 'not found': " + err)
    end

    // Unknown target type
    match \exhaustive\ CheckQuery(session, "String val", "NonExistentType ref")
    | let _: CheckResult val =>
      h.fail("expected error for unknown target type")
    | let err: String val =>
      h.assert_true(
        err.contains("not found"),
        "error should mention 'not found': " + err)
    end

    session.dispose()

class \nodoc\ iso _ImplementorsNominalTest is UnitTest
  fun name(): String => "implementors/nominal"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // Describable trait: Collector and SteppableCollector
    match \exhaustive\ ImplementorsQuery(session, "Describable")
    | let r: ImplementorsResult val =>
      h.assert_eq[String val]("Describable", r.type_name)

      var has_collector = false
      var has_steppable = false
      for n in r.nominal.values() do
        if n == "Collector" then has_collector = true end
        if n == "SteppableCollector" then has_steppable = true end
      end
      h.assert_true(
        has_collector,
        "Collector should be nominal implementor of Describable")
      h.assert_true(
        has_steppable,
        "SteppableCollector should be nominal implementor of Describable")

      // Results should be sorted
      var prev: String val = ""
      for n in r.nominal.values() do
        h.assert_true(
          n >= prev,
          "nominal results not sorted: '" + prev + "' before '" + n + "'")
        prev = n
      end
    | let err: String val =>
      h.fail("implementors Describable failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ImplementorsStructuralTest is UnitTest
  fun name(): String => "implementors/structural"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // Countable interface: CountableItem nominal, StructuralCountable
    // structural
    match \exhaustive\ ImplementorsQuery(session, "Countable")
    | let r: ImplementorsResult val =>
      var has_nominal = false
      for n in r.nominal.values() do
        if n == "CountableItem" then has_nominal = true end
      end
      h.assert_true(
        has_nominal,
        "CountableItem should be nominal implementor of Countable")

      var has_structural = false
      for n in r.structural.values() do
        if n == "StructuralCountable" then has_structural = true end
      end
      h.assert_true(
        has_structural,
        "StructuralCountable should be structural implementor of Countable")

      // Primitives with matching methods are found structurally
      var has_primitive = false
      for n in r.structural.values() do
        if n == "StructuralPrimitive" then has_primitive = true end
      end
      h.assert_true(
        has_primitive,
        "StructuralPrimitive should be structural implementor of Countable")

      // StructuralCountable should NOT be in nominal
      var structural_in_nominal = false
      for n in r.nominal.values() do
        if n == "StructuralCountable" then
          structural_in_nominal = true
        end
      end
      h.assert_false(
        structural_in_nominal,
        "StructuralCountable should not appear in nominal list")
    | let err: String val =>
      h.fail("implementors Countable failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ImplementorsIntersectionProvidesTest is UnitTest
  fun name(): String => "implementors/intersection_provides"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // Steppable trait: SteppableCollector provides (Describable & Steppable)
    match \exhaustive\ ImplementorsQuery(session, "Steppable")
    | let r: ImplementorsResult val =>
      var has_sc = false
      for n in r.nominal.values() do
        if n == "SteppableCollector" then has_sc = true end
      end
      h.assert_true(
        has_sc,
        "SteppableCollector should be found through intersection provides")
    | let err: String val =>
      h.fail("implementors Steppable failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ImplementorsPrivateFilterTest is UnitTest
  fun name(): String => "implementors/private_filter"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // Greetable trait: GreetableUser nominal, no private types
    match \exhaustive\ ImplementorsQuery(session, "Greetable")
    | let r: ImplementorsResult val =>
      var has_greetable_user = false
      for n in r.nominal.values() do
        if n == "GreetableUser" then has_greetable_user = true end
        h.assert_false(
          try n(0)? == '_' else false end,
          "private type should not appear: " + n)
      end
      h.assert_true(
        has_greetable_user,
        "GreetableUser should be implementor of Greetable")
    | let err: String val =>
      h.fail("implementors Greetable failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ImplementorsPackagesTest is UnitTest
  """
  A private type and the type of an object literal are implementors in the
  package of the trait or interface, and not in another package.
  """
  fun name(): String => "implementors/packages"

  fun apply(h: TestHelper) =>
    (let session, _) =
      try _FixtureHelper.compile(h, "implementors_fixture")?
      else h.fail("fixture compilation failed"); return
      end

    match \exhaustive\ ImplementorsQuery(session, "Marked")
    | let r: ImplementorsResult val =>
      let written = Array[String]
      var literals: USize = 0
      for n in r.nominal.values() do
        if n.at("$") then literals = literals + 1 else written.push(n) end
      end
      h.assert_array_eq_unordered[String](
        ["Public"; "_Private"; "OtherPublic"], written)
      // The one in the package of `Marked`
      h.assert_eq[USize](1, literals)
    | let err: String val =>
      h.fail("implementors Marked failed: " + err)
    end

    match \exhaustive\ ImplementorsQuery(session, "Counted")
    | let r: ImplementorsResult val =>
      h.assert_array_eq[String]([], r.nominal)
      h.assert_array_eq[String](["_PrivateCounted"], r.structural)
    | let err: String val =>
      h.fail("implementors Counted failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ImplementorsErrorTest is UnitTest
  fun name(): String => "implementors/error"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // Non-trait type
    match \exhaustive\ ImplementorsQuery(session, "Collector")
    | let _: ImplementorsResult val =>
      h.fail("expected error for non-trait type")
    | let err: String val =>
      h.assert_true(
        err.contains("not a trait or interface"),
        "error should say not a trait or interface: " + err)
    end

    // Unknown type
    match \exhaustive\ ImplementorsQuery(session, "NonExistentType")
    | let _: ImplementorsResult val =>
      h.fail("expected error for unknown type")
    | let err: String val =>
      h.assert_true(
        err.contains("not found"),
        "error should mention 'not found': " + err)
    end

    session.dispose()

primitive \nodoc\ _FixtureHelper
  fun compile(h: TestHelper, fixture: String = "fixture")
    : (CompileSession, Program val) ?
  =>
    let fixture_dir =
      Path.join(Path.dir(__loc.file()), fixture)
    let pony_path =
      match \exhaustive\ PonyPath(h.env)
      | let pp: String => pp
      | None =>
        h.fail("PONYPATH not set")
        error
      end

    let session =
      CompileSession(
        FilePath(FileAuth(h.env.root), fixture_dir),
        pony_path
        where limit = PassExpr)

    match \exhaustive\ session.program()
    | let prog: Program val =>
      (session, prog)
    | None =>
      let errs = session.errors()
      let msg =
        try errs(0)?.msg
        else "unknown error"
        end
      h.fail("fixture compilation failed: " + msg)
      session.dispose()
      error
    end

  fun fixture_path(h: TestHelper): String =>
    Path.join(Path.dir(__loc.file()), "fixture/main.pony")

  fun find_scope_entry(
    result: ScopeResult val,
    target: String val)
    : (ScopeEntry val | None)
  =>
    for entry in result.entries.values() do
      if entry.name == target then return entry end
    end

  fun find_export(
    result: ExportsResult val,
    target: String val)
    : (ExportEntry val | None)
  =>
    for entry in result.entries.values() do
      if entry.name == target then return entry end
    end

  fun find_method(
    methods: Array[MethodInfo val] val,
    target: String val)
    : (MethodInfo val | None)
  =>
    for m in methods.values() do
      if m.name == target then return m end
    end

  fun has_method(
    methods: Array[MethodInfo val] val,
    target: String val)
    : Bool
  =>
    for m in methods.values() do
      if m.name == target then return true end
    end
    false

  fun has_not_callable(
    not_callable: Array[(MethodInfo val, String val)] val,
    target: String val)
    : Bool
  =>
    for (m, _) in not_callable.values() do
      if m.name == target then return true end
    end
    false

  fun find_type_def(
    program: Program val,
    type_name: String val)
    : (AST box | None)
  =>
    for pkg in program.modules() do
      for mod in pkg.files() do
        let mod_ast = mod.ast
        var child: (AST box | None) = mod_ast.child()
        while true do
          match \exhaustive\ child
          | let node: AST box =>
            if TokenIds.is_entity(node.id()) then
              try
                match node(0)?.token_value()
                | let n: String val if n == type_name => return node
                end
              end
            end
            child = node.sibling()
          | None => break
          end
        end
      end
    end

class \nodoc\ iso _CapSubtypingBasicTest is UnitTest
  fun name(): String => "cap_subtyping/basic"

  fun apply(h: TestHelper) =>
    // ref <: box <: tag
    h.assert_true(
      CapSubtyping.is_sub("ref", "box"),
      "ref should be subtype of box")
    h.assert_true(
      CapSubtyping.is_sub("box", "tag"),
      "box should be subtype of tag")
    h.assert_true(
      CapSubtyping.is_sub("ref", "tag"),
      "ref should be subtype of tag (transitive)")

    // val <: box <: tag
    h.assert_true(
      CapSubtyping.is_sub("val", "box"),
      "val should be subtype of box")
    h.assert_true(
      CapSubtyping.is_sub("val", "tag"),
      "val should be subtype of tag")

    // iso <: tag (non-ephemeral iso can only become tag)
    h.assert_true(
      CapSubtyping.is_sub("iso", "tag"),
      "iso should be subtype of tag")

    // trn <: box (non-ephemeral trn can only become box)
    h.assert_true(
      CapSubtyping.is_sub("trn", "box"),
      "trn should be subtype of box")

    // trn <: tag
    h.assert_true(
      CapSubtyping.is_sub("trn", "tag"),
      "trn <: tag")

    // Negative cases
    h.assert_false(
      CapSubtyping.is_sub("box", "ref"),
      "box should not be subtype of ref")
    h.assert_false(
      CapSubtyping.is_sub("tag", "val"),
      "tag should not be subtype of val")
    h.assert_false(
      CapSubtyping.is_sub("val", "ref"),
      "val should not be subtype of ref")
    h.assert_false(
      CapSubtyping.is_sub("box", "val"),
      "box should not be subtype of val")
    h.assert_false(
      CapSubtyping.is_sub("ref", "val"),
      "ref should not be subtype of val")
    h.assert_false(
      CapSubtyping.is_sub("iso", "ref"),
      "non-ephemeral iso should not be subtype of ref")
    h.assert_false(
      CapSubtyping.is_sub("trn", "ref"),
      "non-ephemeral trn should not be subtype of ref")

    // Reflexive
    h.assert_true(CapSubtyping.is_sub("ref", "ref"), "ref <: ref")
    h.assert_true(CapSubtyping.is_sub("val", "val"), "val <: val")
    h.assert_true(CapSubtyping.is_sub("box", "box"), "box <: box")
    h.assert_true(CapSubtyping.is_sub("tag", "tag"), "tag <: tag")
    h.assert_true(CapSubtyping.is_sub("iso", "iso"), "iso <: iso")
    h.assert_true(CapSubtyping.is_sub("trn", "trn"), "trn <: trn")

class \nodoc\ iso _CapSubtypingEphemeralTest is UnitTest
  fun name(): String => "cap_subtyping/ephemeral"

  fun apply(h: TestHelper) =>
    // iso^ can become anything
    h.assert_true(
      CapSubtyping.is_sub_ephemeral("iso", true, "ref", false),
      "iso^ should be subtype of ref")
    h.assert_true(
      CapSubtyping.is_sub_ephemeral("iso", true, "val", false),
      "iso^ should be subtype of val")
    h.assert_true(
      CapSubtyping.is_sub_ephemeral("iso", true, "box", false),
      "iso^ should be subtype of box")
    h.assert_true(
      CapSubtyping.is_sub_ephemeral("iso", true, "trn", false),
      "iso^ should be subtype of trn")

    // trn^ can become ref, val, box
    h.assert_true(
      CapSubtyping.is_sub_ephemeral("trn", true, "ref", false),
      "trn^ should be subtype of ref")
    h.assert_true(
      CapSubtyping.is_sub_ephemeral("trn", true, "val", false),
      "trn^ should be subtype of val")
    h.assert_true(
      CapSubtyping.is_sub_ephemeral("trn", true, "box", false),
      "trn^ should be subtype of box")

    // trn^ cannot become iso
    h.assert_false(
      CapSubtyping.is_sub_ephemeral("trn", true, "iso", false),
      "trn^ should not be subtype of iso")

    // Ephemeral on both sides
    h.assert_true(
      CapSubtyping.is_sub_ephemeral("iso", true, "ref", true),
      "iso^ should be subtype of ref^")
    h.assert_true(
      CapSubtyping.is_sub_ephemeral("ref", false, "box", true),
      "ref should be subtype of box^")

class \nodoc\ iso _CapSubtypingInvalidTest is UnitTest
  fun name(): String => "cap_subtyping/invalid"

  fun apply(h: TestHelper) =>
    h.assert_false(
      CapSubtyping.is_sub("bogus", "ref"),
      "unrecognized cap should return false")
    h.assert_false(
      CapSubtyping.is_sub("ref", "bogus"),
      "unrecognized cap should return false")
    h.assert_false(
      CapSubtyping.is_sub("", "ref"),
      "empty cap should return false")

class \nodoc\ iso _MethodEnumeratorOwnTest is UnitTest
  fun name(): String => "method_enumerator/own_methods"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    let type_ast =
      match \exhaustive\ _FixtureHelper.find_type_def(prog, "CapMethods")
      | let t: AST box => t
      | None => h.fail("CapMethods type not found"); session.dispose(); return
      end

    let all = MethodEnumerator.methods(type_ast, "CapMethods")

    h.assert_eq[USize](8, all.size())

    match \exhaustive\ _FixtureHelper.find_method(all, "read_only")
    | let m: MethodInfo val =>
      h.assert_eq[String val]("box", m.receiver_cap)
      h.assert_eq[String val]("fun", m.kind)
      h.assert_eq[String val]("CapMethods", m.source_type)
      h.assert_false(m.is_partial, "read_only is not partial")
      h.assert_true(
        m.return_type.contains("USize"),
        "read_only return type should contain USize")
    | None => h.fail("expected 'read_only' in methods")
    end

    match \exhaustive\ _FixtureHelper.find_method(all, "mutate")
    | let m: MethodInfo val =>
      h.assert_eq[String val]("ref", m.receiver_cap)
      h.assert_eq[String val]("fun", m.kind)
    | None => h.fail("expected 'mutate' in methods")
    end

    match \exhaustive\ _FixtureHelper.find_method(all, "immutable_op")
    | let m: MethodInfo val =>
      h.assert_eq[String val]("val", m.receiver_cap)
      h.assert_true(
        m.return_type.contains("String"),
        "immutable_op return type should contain String")
    | None => h.fail("expected 'immutable_op' in methods")
    end

    match \exhaustive\ _FixtureHelper.find_method(all, "identity")
    | let m: MethodInfo val =>
      h.assert_eq[String val]("tag", m.receiver_cap)
      h.assert_true(
        m.return_type.contains("None"),
        "identity return type should contain None")
    | None => h.fail("expected 'identity' in methods")
    end

    match \exhaustive\ _FixtureHelper.find_method(all, "partial_lookup")
    | let m: MethodInfo val =>
      h.assert_true(m.is_partial, "partial_lookup should be partial")
      h.assert_eq[String val]("box", m.receiver_cap)
    | None => h.fail("expected 'partial_lookup' in methods")
    end

    // Constructors
    match \exhaustive\ _FixtureHelper.find_method(all, "create")
    | let m: MethodInfo val =>
      h.assert_eq[String val]("new", m.kind)
    | None => h.fail("expected 'create' constructor")
    end

    match \exhaustive\ _FixtureHelper.find_method(all, "from_value")
    | let m: MethodInfo val =>
      h.assert_eq[String val]("new", m.kind)
    | None => h.fail("expected 'from_value' constructor")
    end

    session.dispose()

class \nodoc\ iso _MethodEnumeratorInheritedTest is UnitTest
  fun name(): String => "method_enumerator/inherited"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    // Collector is Describable — inherits describe() but defines its own
    let collector_ast =
      match \exhaustive\ _FixtureHelper.find_type_def(prog, "Collector")
      | let t: AST box => t
      | None =>
        h.fail("Collector type not found"); session.dispose(); return
      end

    let collector_methods =
      MethodEnumerator.methods(collector_ast, "Collector")

    // describe is defined on Collector itself — source_type is Collector
    match \exhaustive\ _FixtureHelper.find_method(collector_methods, "describe")
    | let m: MethodInfo val =>
      h.assert_eq[String val]("Collector", m.source_type)
    | None => h.fail("expected 'describe' in Collector methods")
    end

    // SteppableCollector is (Describable & Steppable)
    let sc_ast =
      match \exhaustive\ _FixtureHelper.find_type_def(
        prog, "SteppableCollector")
      | let t: AST box => t
      | None =>
        h.fail("SteppableCollector not found"); session.dispose(); return
      end

    let sc_methods =
      MethodEnumerator.methods(sc_ast, "SteppableCollector")

    // describe comes from SteppableCollector itself
    match \exhaustive\ _FixtureHelper.find_method(sc_methods, "describe")
    | let m: MethodInfo val =>
      h.assert_eq[String val]("SteppableCollector", m.source_type)
    | None => h.fail("expected 'describe' in SteppableCollector methods")
    end

    // step comes from SteppableCollector itself
    match \exhaustive\ _FixtureHelper.find_method(sc_methods, "step")
    | let m: MethodInfo val =>
      h.assert_eq[String val]("SteppableCollector", m.source_type)
    | None => h.fail("expected 'step' in SteppableCollector methods")
    end

    // GreetableUser overrides greet() but inherits farewell()
    let gu_ast =
      match \exhaustive\ _FixtureHelper.find_type_def(prog, "GreetableUser")
      | let t: AST box => t
      | None =>
        h.fail("GreetableUser not found"); session.dispose(); return
      end

    let gu_methods =
      MethodEnumerator.methods(gu_ast, "GreetableUser")

    match \exhaustive\ _FixtureHelper.find_method(gu_methods, "greet")
    | let m: MethodInfo val =>
      h.assert_eq[String val]("GreetableUser", m.source_type)
    | None => h.fail("expected 'greet' in GreetableUser methods")
    end

    // Trait default bodies appear as own methods in the AST
    match \exhaustive\ _FixtureHelper.find_method(gu_methods, "farewell")
    | let m: MethodInfo val =>
      h.assert_eq[String val]("GreetableUser", m.source_type)
    | None => h.fail("expected 'farewell' in GreetableUser methods")
    end

    session.dispose()

class \nodoc\ iso _MethodEnumeratorParamsTest is UnitTest
  fun name(): String => "method_enumerator/params"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    let type_ast =
      match \exhaustive\ _FixtureHelper.find_type_def(prog, "CapMethods")
      | let t: AST box => t
      | None => h.fail("CapMethods not found"); session.dispose(); return
      end

    let all = MethodEnumerator.methods(type_ast, "CapMethods")

    // with_default has two params, second has a default
    match \exhaustive\ _FixtureHelper.find_method(all, "with_default")
    | let m: MethodInfo val =>
      h.assert_eq[USize](2, m.params.size())
      try
        let p1 = m.params(0)?
        h.assert_eq[String val]("a", p1.name)
        h.assert_true(
          p1.param_type.contains("USize"),
          "first param type should contain USize")
        h.assert_false(p1.has_default, "first param has no default")
      else
        h.fail("error accessing first param")
      end
      try
        let p2 = m.params(1)?
        h.assert_eq[String val]("b", p2.name)
        h.assert_true(
          p2.param_type.contains("USize"),
          "second param type should contain USize")
        h.assert_true(p2.has_default, "second param has default")
      else
        h.fail("error accessing second param")
      end
    | None => h.fail("expected 'with_default' in methods")
    end

    // read_only has no params
    match \exhaustive\ _FixtureHelper.find_method(all, "read_only")
    | let m: MethodInfo val =>
      h.assert_eq[USize](0, m.params.size())
    | None => h.fail("expected 'read_only' in methods")
    end

    // mutate has one param
    match \exhaustive\ _FixtureHelper.find_method(all, "mutate")
    | let m: MethodInfo val =>
      h.assert_eq[USize](1, m.params.size())
      try
        let p = m.params(0)?
        h.assert_eq[String val]("v", p.name)
      else
        h.fail("error accessing mutate param")
      end
    | None => h.fail("expected 'mutate' in methods")
    end

    session.dispose()

class \nodoc\ iso _MethodEnumeratorSynthesizedParamsTest is UnitTest
  """
  The parameters of methods the compiler adds are listed with the names a
  user sees: `that` for a primitive's `eq` and `ne`, and `rto` for `Main`'s
  `runtime_override_defaults`.
  """
  fun name(): String => "method_enumerator/synthesized_params"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    match \exhaustive\ _FixtureHelper.find_type_def(prog, "Helpers")
    | let t: AST box =>
      let methods = MethodEnumerator.methods(t, "Helpers")
      for method in ["eq"; "ne"].values() do
        match \exhaustive\ _FixtureHelper.find_method(methods, method)
        | let m: MethodInfo val =>
          try
            h.assert_eq[String val]("that", m.params(0)?.name)
          else
            h.fail("expected a parameter on " + method)
          end
        | None => h.fail("expected '" + method + "' in Helpers methods")
        end
      end
    | None => h.fail("Helpers not found")
    end

    match \exhaustive\ _FixtureHelper.find_type_def(prog, "Main")
    | let t: AST box =>
      let methods = MethodEnumerator.methods(t, "Main")
      match \exhaustive\ _FixtureHelper.find_method(
        methods, "runtime_override_defaults")
      | let m: MethodInfo val =>
        try
          h.assert_eq[String val]("rto", m.params(0)?.name)
        else
          h.fail("expected a parameter on runtime_override_defaults")
        end
      | None => h.fail("expected 'runtime_override_defaults' in Main methods")
      end
    | None => h.fail("Main not found")
    end

    session.dispose()

class \nodoc\ iso _MethodEnumeratorCallableAtTest is UnitTest
  fun name(): String => "method_enumerator/callable_at"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    let type_ast =
      match \exhaustive\ _FixtureHelper.find_type_def(prog, "CapMethods")
      | let t: AST box => t
      | None => h.fail("CapMethods not found"); session.dispose(); return
      end

    let all = MethodEnumerator.methods(type_ast, "CapMethods")

    // At val: box and tag methods callable, ref not callable
    (let val_callable, let val_not) =
      MethodEnumerator.callable_at(all, "val")

    h.assert_true(
      _FixtureHelper.has_method(val_callable, "read_only"),
      "read_only (box) should be callable at val")
    h.assert_true(
      _FixtureHelper.has_method(val_callable, "identity"),
      "identity (tag) should be callable at val")
    h.assert_true(
      _FixtureHelper.has_method(val_callable, "immutable_op"),
      "immutable_op (val) should be callable at val")
    h.assert_true(
      _FixtureHelper.has_not_callable(val_not, "mutate"),
      "mutate (ref) should not be callable at val")

    // At ref: ref, box, tag callable; val not callable
    (let ref_callable, let ref_not) =
      MethodEnumerator.callable_at(all, "ref")

    h.assert_true(
      _FixtureHelper.has_method(ref_callable, "read_only"),
      "read_only (box) should be callable at ref")
    h.assert_true(
      _FixtureHelper.has_method(ref_callable, "mutate"),
      "mutate (ref) should be callable at ref")
    h.assert_true(
      _FixtureHelper.has_method(ref_callable, "identity"),
      "identity (tag) should be callable at ref")
    h.assert_true(
      _FixtureHelper.has_not_callable(ref_not, "immutable_op"),
      "immutable_op (val) should not be callable at ref")

    // At tag: only tag methods callable
    (let tag_callable, let tag_not) =
      MethodEnumerator.callable_at(all, "tag")

    h.assert_true(
      _FixtureHelper.has_method(tag_callable, "identity"),
      "identity (tag) should be callable at tag")
    h.assert_true(
      _FixtureHelper.has_not_callable(tag_not, "read_only"),
      "read_only (box) should not be callable at tag")
    h.assert_true(
      _FixtureHelper.has_not_callable(tag_not, "mutate"),
      "mutate (ref) should not be callable at tag")

    // Constructors should not appear in callable or not_callable
    h.assert_false(
      _FixtureHelper.has_method(val_callable, "create"),
      "constructors excluded from callable_at")
    h.assert_false(
      _FixtureHelper.has_not_callable(val_not, "create"),
      "constructors excluded from callable_at")

    // Behaviors are always callable regardless of receiver cap
    let worker_ast =
      match \exhaustive\ _FixtureHelper.find_type_def(prog, "Worker")
      | let t: AST box => t
      | None => h.fail("Worker not found"); session.dispose(); return
      end

    let worker_all = MethodEnumerator.methods(worker_ast, "Worker")
    (let worker_callable, _) =
      MethodEnumerator.callable_at(worker_all, "tag")
    h.assert_true(
      _FixtureHelper.has_method(worker_callable, "work"),
      "behavior 'work' should be callable at tag")

    session.dispose()

class \nodoc\ iso _ScopeInheritedMethodTypeParamTest is UnitTest
  """
  Scope inside a generic method that `ScopeInheritedHolder` inherits from
  `ScopeInherited` is the trait's own method, with the method's type
  parameter by the name written in the trait, even though the class comes
  before the trait in the fixture: the class's copy of the method is not
  looked in.
  """
  fun name(): String => "scope/inherited-method-type-param"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let fixture_file = _FixtureHelper.fixture_path(h)

    // r at line 232 inside ScopeInherited.pick
    match \exhaustive\ ScopeQuery(session, fixture_file, 232, 5)
    | let result: ScopeResult val =>
      match \exhaustive\ _FixtureHelper.find_scope_entry(result, "R")
      | let e: ScopeEntry val =>
        h.assert_eq[String val]("typeparam", e.kind)
      | None =>
        h.fail("expected 'R' in scope")
      end

      // The class's own type parameter is in scope only in the class's copy
      // of the method.
      match \exhaustive\ _FixtureHelper.find_scope_entry(result, "S")
      | let e: ScopeEntry val =>
        h.fail("'S' is in scope: the class's copy was looked in")
      | None => None
      end
    | let err: String val =>
      h.fail("scope at 232:5 failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ImplementorsInheritedLiteralTest is UnitTest
  """
  An object literal written in a trait's method makes one class, when the
  trait's method is checked, however many classes take the method. That
  class is listed once as an implementor of the trait the literal provides.
  """
  fun name(): String => "implementors/inherited_literal"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end

    match \exhaustive\ ImplementorsQuery(session, "AgentLiteralMarker")
    | let r: ImplementorsResult val =>
      h.assert_eq[USize](1, r.nominal.size())
      try
        let listed = r.nominal(0)?
        match \exhaustive\ _FixtureHelper.find_type_def(prog, listed)
        | let def: AST box =>
          h.assert_true(
            def.has_annotation("ponyint_anon_trait"),
            listed + " is not the class made in the trait's own check")
        | None =>
          h.fail("no class named " + listed)
        end
      else
        h.fail("no implementor")
      end
    | let err: String val =>
      h.fail("implementors AgentLiteralMarker failed: " + err)
    end

    session.dispose()

class \nodoc\ iso _ScopeLiteralFieldsTest is UnitTest
  """
  ScopeQuery classifies earlier object literal fields as `field` inside later
  initialisers while applying sendability checks inside `recover` blocks.
  """
  fun name(): String => "scope/object_literal_fields"

  fun apply(h: TestHelper) =>
    (let session, let prog) =
      try _FixtureHelper.compile(h)?
      else h.fail("fixture compilation failed"); return
      end
    let fixture_file = _FixtureHelper.fixture_path(h)

    // `a` at line 260 col 32 inside `recover val a + 1 end`
    match \exhaustive\ ScopeQuery(session, fixture_file, 260, 32)
    | let result: ScopeResult val =>
      h.assert_true(result.in_recover, "expected in_recover=true")
      match \exhaustive\ _FixtureHelper.find_scope_entry(result, "a")
      | let e: ScopeEntry val =>
        h.assert_eq[String val]("field", e.kind)
        h.assert_true(e.accessible, "sendable earlier literal field accessible")
      | None =>
        h.fail("expected earlier literal field 'a' in scope")
      end

      match \exhaustive\ _FixtureHelper.find_scope_entry(result, "cell")
      | let e: ScopeEntry val =>
        h.assert_eq[String val]("field", e.kind)
        h.assert_false(
          e.accessible,
          "non-sendable earlier literal field must not be accessible")
        match \exhaustive\ e.reason
        | let r: String val =>
          h.assert_true(
            r.contains("ref not accessible in recover block"),
            "unexpected reason: " + r)
        | None =>
          h.fail("expected recover inaccessibility reason for 'cell'")
        end
      | None =>
        h.fail("expected earlier literal field 'cell' in scope")
      end
    | let err: String val =>
      h.fail("scope at 260:32 failed: " + err)
    end

    session.dispose()
