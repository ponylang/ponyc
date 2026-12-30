use ".."
use "pony_test"
use "files"
use "json"
use "collections"

primitive \nodoc\ _HoverIntegrationTests is TestList
  new make() => None

  fun tag tests(test: PonyTest) =>
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let server = _LspTestServer(workspace_dir)
    test(_HoverIntegrationClassTest.create(server))
    test(_HoverIntegrationActorTest.create(server))
    test(_HoverIntegrationAliasTest.create(server))
    test(_HoverIntegrationInterfaceTest.create(server))
    test(_HoverIntegrationPrimitiveTest.create(server))
    test(_HoverIntegrationTraitTest.create(server))
    test(_HoverIntegrationStructTest.create(server))
    test(_HoverIntegrationTypeInferenceTest.create(server))
    test(_HoverIntegrationReceiverCapabilityTest.create(server))
    test(_HoverIntegrationComplexTypesTest.create(server))
    test(_HoverIntegrationFunctionTest.create(server))
    test(_HoverIntegrationGenericsTest.create(server))
    test(_HoverIntegrationLiteralsTest.create(server))
    test(_HoverIntegrationCapKeywordTest.create(server))
    test(_HoverIntegrationFieldDocstringTest.create(server))
    test(_HoverIntegrationLambdaTest.create(server))
    test(_HoverIntegrationInheritedLiteralTest.create(server))
    test(_HoverIntegrationSynthesizedEqTest.create(server))
    test(_HoverIntegrationActorLiteralCaptureTest.create(server))
    test(_HoverIntegrationIgnoredParameterTest.create(server))
    test(_HoverIntegrationTypeFormsTest.create(server))
    test(_HoverIntegrationUnwrittenNamesTest.create(server))
    test(_HoverIntegrationLocalInitialiserTest.create(server))
    test(_HoverIntegrationUnwrittenTokensTest.create(server))
    test(_HoverIntegrationCapturesTest.create(server))

class \nodoc\ iso _HoverIntegrationLiteralsTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/literals"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_literals.pony",
      [ // variable declarations show their types
        _HoverChecker(11, 8, ["let integer: U32 val"])
        _HoverChecker(12, 8, ["let hex: U32 val"])
        _HoverChecker(13, 8, ["let binary: U32 val"])
        _HoverChecker(14, 8, ["let float_val: F64 val"])
        _HoverChecker(15, 8, ["let string_val: String val"])
        _HoverChecker(16, 8, ["let char_val: U32 val"])
        _HoverChecker(17, 8, ["let bool_true: Bool val"])
        _HoverChecker(18, 8, ["let bool_false: Bool val"])
        _HoverChecker(19, 8, ["let array_val: Array[U32 val] ref"])
        // no hover on literal values
        _HoverChecker(11, 23, [])
        _HoverChecker(12, 19, [])
        _HoverChecker(13, 22, [])
        _HoverChecker(14, 25, [])
        _HoverChecker(15, 29, [])
        _HoverChecker(16, 24, [])
        _HoverChecker(17, 26, [])
        _HoverChecker(18, 27, [])
        _HoverChecker(19, 33, [])])

class \nodoc\ iso _HoverIntegrationClassTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/class"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_class.pony",
      [ _HoverChecker(
          0,
          6,
          ["class _Class"; "A simple class for exercising LSP hover."])
        // field declarations
        _HoverChecker(4, 6, ["let field_name: String val"])
        _HoverChecker(5, 6, ["var mutable_field: U32 val"])
        _HoverChecker(
          6,
          8,
          ["embed embedded_field: Array[String val] ref"])
        // no hover on field declaration keywords
        _HoverChecker(4, 2, [])
        _HoverChecker(4, 4, [])
        _HoverChecker(5, 2, [])
        _HoverChecker(5, 4, [])
        _HoverChecker(6, 2, [])
        _HoverChecker(6, 6, [])
        // constructor declaration
        _HoverChecker(8, 6, ["new ref create(name: String val)"])
        // field usages
        _HoverChecker(9, 4, ["let field_name: String val"])
        _HoverChecker(10, 4, ["var mutable_field: U32 val"])
        _HoverChecker(16, 4, ["let field_name: String val"])
        _HoverChecker(28, 4, ["var mutable_field: U32 val"])
        // no hover on 'class' keyword
        _HoverChecker(0, 0, [])
        _HoverChecker(0, 2, [])
        // no hover on 'new' keyword
        _HoverChecker(8, 2, [])
        _HoverChecker(8, 4, [])
        // no hover on receiver capability keyword
        _HoverChecker(24, 6, [])
        _HoverChecker(24, 8, [])
        // no hover on docstring or blank line
        _HoverChecker(1, 2, [])
        _HoverChecker(2, 4, [])
        _HoverChecker(7, 0, [])])

class \nodoc\ iso _HoverIntegrationActorTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/actor"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_actor.pony",
      [ _HoverChecker(
          0,
          6,
          ["actor _Actor"; "A simple actor for exercising LSP hover."])
        _HoverChecker(6, 6, ["new tag create(name': String val)"])
        _HoverChecker(
          9,
          5,
          ["be tag do_something(value: U64 val)"],
          ["): None val"])
        // beref call site: same signature, no return type
        _HoverChecker(
          13,
          4,
          ["be tag do_something(value: U64 val)"],
          ["): None val"])
        // no hover on 'actor' keyword
        _HoverChecker(0, 0, [])
        _HoverChecker(0, 2, [])
        // no hover on 'new' keyword
        _HoverChecker(6, 2, [])
        _HoverChecker(6, 4, [])
        // no hover on 'be' keyword
        _HoverChecker(9, 2, [])
        _HoverChecker(9, 3, [])])

class \nodoc\ iso _HoverIntegrationAliasTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/alias"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_alias.pony",
      [ _HoverChecker(
          0,
          5,
          ["type _Alias"; "A simple alias for exercising LSP hover."])
        // no hover on 'type' keyword
        _HoverChecker(0, 0, [])
        _HoverChecker(0, 2, [])])

class \nodoc\ iso _HoverIntegrationInterfaceTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/interface"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_interface.pony",
      [ _HoverChecker(
          0,
          10,
          [ "interface _Interface"
            "A simple interface for exercising LSP hover."])
        // no hover on 'interface' keyword
        _HoverChecker(0, 0, [])
        _HoverChecker(0, 4, [])
        // no hover on return type capability keyword
        _HoverChecker(4, 31, [])
        _HoverChecker(4, 33, [])])

class \nodoc\ iso _HoverIntegrationPrimitiveTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/primitive"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_primitive.pony",
      [ _HoverChecker(
          0,
          10,
          [ "primitive _Primitive"
            "A simple primitive for exercising LSP hover."])
        // no hover on 'primitive' keyword
        _HoverChecker(0, 0, [])
        _HoverChecker(0, 4, [])])

class \nodoc\ iso _HoverIntegrationTraitTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/trait"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_trait.pony",
      [ _HoverChecker(
          0,
          6,
          ["trait _Trait"; "A simple trait for exercising LSP hover."])
        // no hover on 'trait' keyword
        _HoverChecker(0, 0, [])
        _HoverChecker(0, 2, [])])

class \nodoc\ iso _HoverIntegrationFunctionTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/function"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_function.pony",
      [ _HoverChecker(
          15,
          6,
          [ "fun box helper_method(input: String val): String val"
            "A helper method that processes input."])
        _HoverChecker(
          21,
          6,
          [ "fun box method_with_multiple_params" +
            "(x: U32 val, y: String val, flag: Bool val): String val"
            "Method with multiple parameters for testing."])
        _HoverChecker(
          11,
          23,
          [ "fun box helper_method(input: String val): String val"
            "A helper method that processes input."])
        _HoverChecker(
          12,
          23,
          [ "fun box method_with_multiple_params" +
            "(x: U32 val, y: String val, flag: Bool val): String val"
            "Method with multiple parameters for testing."])
        _HoverChecker(11, 8, ["let result1: String val"])
        _HoverChecker(12, 8, ["let result2: String val"])
        // no hover on local variable declaration keywords
        _HoverChecker(11, 4, [])
        _HoverChecker(11, 6, [])
        _HoverChecker(12, 4, [])
        _HoverChecker(12, 6, [])
        // parameter declarations
        _HoverChecker(15, 20, ["input: String val"])
        _HoverChecker(21, 34, ["x: U32 val"])
        _HoverChecker(21, 42, ["y: String val"])
        _HoverChecker(21, 53, ["flag: Bool val"])
        // parameter usages
        _HoverChecker(19, 4, ["input: String val"])
        _HoverChecker(25, 4, ["y: String val"])
        // ref receiver method
        _HoverChecker(
          27,
          10,
          [ "fun ref mutable_method(value: U32 val)"
            "A method with a ref receiver capability."])
        // no hover on 'fun' keyword or receiver capability keyword
        _HoverChecker(15, 2, [])
        _HoverChecker(15, 4, [])
        _HoverChecker(27, 2, [])
        _HoverChecker(27, 3, [])
        _HoverChecker(27, 4, [])
        _HoverChecker(27, 6, [])
        _HoverChecker(27, 8, [])
        // this reference
        _HoverChecker(11, 18, [])
        // var local declaration and usage
        _HoverChecker(37, 8, ["var counter: U32 val"])
        _HoverChecker(38, 17, ["var counter: U32 val"])
        // no hover on var declaration keyword
        _HoverChecker(37, 4, [])
        _HoverChecker(37, 6, [])])

class \nodoc\ iso _HoverIntegrationStructTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/struct"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_struct.pony",
      [ _HoverChecker(
          0,
          7,
          ["struct _Struct"; "A simple struct for exercising LSP hover."])
        // no hover on 'struct' keyword
        _HoverChecker(0, 0, [])
        _HoverChecker(0, 5, [])])

class \nodoc\ iso _HoverIntegrationTypeInferenceTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/type_inference"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_type_inference.pony",
      [ _HoverChecker(18, 8, ["let inferred_string: String val"])
        _HoverChecker(21, 8, ["let inferred_bool: Bool"])
        _HoverChecker(24, 8, ["let inferred_array: Array[U32 val] ref"])
        _HoverChecker(26, 4, ["let inferred_string: String val"])
        _HoverChecker(26, 22, ["let inferred_bool: Bool"])
        _HoverChecker(26, 47, ["let inferred_array: Array[U32 val] ref"])])

class \nodoc\ iso _HoverIntegrationReceiverCapabilityTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/receiver_capability"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_receiver_capability.pony",
      [ _HoverChecker(5, 10, ["fun box boxed_method(): String val"])
        _HoverChecker(13, 10, ["fun val valued_method(): String val"])
        _HoverChecker(20, 10, ["fun ref mutable_method()"])
        // no hover on receiver capability keywords
        _HoverChecker(5, 6, [])
        _HoverChecker(5, 8, [])
        _HoverChecker(13, 6, [])
        _HoverChecker(13, 8, [])
        _HoverChecker(20, 6, [])
        _HoverChecker(20, 8, [])])

class \nodoc\ iso _HoverIntegrationComplexTypesTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/complex_types"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_complex_types.pony",
      [ _HoverChecker(
          11,
          8,
          ["let union_type: (String val | U32 val | None val)"])
        _HoverChecker(
          12,
          8,
          ["let tuple_type: (String val, U32 val, Bool val)"])
        _HoverChecker(
          13,
          4,
          ["let union_type: (String val | U32 val | None val)"])
        _HoverChecker(
          13,
          26,
          ["let tuple_type: (String val, U32 val, Bool val)"])])

class \nodoc\ iso _HoverIntegrationGenericsTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/generics"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_generics.pony",
      [ // trait _Generics
        _HoverChecker(
          0,
          6,
          [ "trait _Generics[T: _Generics[T] box]"
            "A trait demonstrating recursive type constraints."])
        _HoverChecker(5, 6, ["fun box compare(that: box->T): I32 val"])
        // class _GenericsDemo
        _HoverChecker(
          7,
          6,
          [ "class _GenericsDemo[T: Any val]"
            "Demonstrates hover on generic classes with type parameters."])
        _HoverChecker(12, 6, ["let _value: T"])
        _HoverChecker(
          17,
          6,
          ["fun box get(): T"; "Returns the stored value."])
        _HoverChecker(
          23,
          6,
          [ "fun box with_generic_param[U: Any val](other: U): (T, U)"
            "A generic method with its own type parameter."])
        // class _GenericPair
        _HoverChecker(
          30,
          6,
          [ "class _GenericPair[A: Any val, B: Any val]"
            "Demonstrates multiple type parameters."])
        _HoverChecker(35, 6, ["let first: A"])
        _HoverChecker(36, 6, ["let second: B"])
        _HoverChecker(
          42,
          6,
          ["fun box get_first(): A"; "Returns the first element."])
        _HoverChecker(
          48,
          6,
          ["fun box get_second(): B"; "Returns the second element."])
        // class _GenericContainer
        _HoverChecker(
          54,
          6,
          [ "class _GenericContainer[T: Stringable val]"
            "Demonstrates type constraints on generic parameters."])
        _HoverChecker(59, 6, ["let _items: Array[T] ref"])
        _HoverChecker(
          64,
          10,
          ["fun ref add(item: T)"; "Add an item to the container."])
        _HoverChecker(
          70,
          6,
          [ "fun box get_strings(): Array[String val] ref"
            "Returns string representations of all items."])
        _HoverChecker(75, 8, ["let result: Array[String val] ref"])
        // actor _GenericActor
        _HoverChecker(
          81,
          6,
          [ "actor _GenericActor[T: Any val]"
            "Demonstrates generic actors."])
        _HoverChecker(86, 6, ["var _state: T"])
        _HoverChecker(
          91,
          5,
          [ "be tag update(new_state: T)"
            "Updates the actor's state."],
          ["): None val"])
        _HoverChecker(
          97,
          5,
          [ "be tag process[U: Any val](data: U)"
            "A generic behaviour with its own type parameter."],
          ["): None val"])
        // primitive _GenericHelper
        _HoverChecker(
          104,
          10,
          [ "primitive _GenericHelper"
            "Demonstrates generic methods in primitives."])
        _HoverChecker(
          108,
          6,
          [ "fun box identity[T: Any val](value: T): T"
            "A generic identity function."])
        _HoverChecker(
          115,
          6,
          [ "fun box create_pair[A: Any val, B: Any val](a: A, b: B): (A, B)"
            "Creates a tuple from two values of different types."])
        _HoverChecker(
          121,
          6,
          [ "fun box apply[T: Any val](): Array[T] ref"
            "Creates an empty array of any type."])
        // class _GenericUsageDemo - instantiated generics
        _HoverChecker(
          128,
          6,
          [ "class _GenericUsageDemo"
            "Demonstrates hover on instantiated generic types."])
        _HoverChecker(
          141,
          8,
          ["let pair: _GenericPair[String val, U32 val] ref"])
        _HoverChecker(
          142,
          8,
          ["let container: _GenericContainer[String val] ref"])
        _HoverChecker(143, 8, ["let numbers: _GenericsDemo[U64 val] ref"])
        _HoverChecker(148, 8, ["let first: String val"])
        _HoverChecker(
          148,
          21,
          ["fun box get_first(): A"; "Returns the first element."])
        _HoverChecker(151, 8, ["let result: (U64 val, String val)"])
        _HoverChecker(
          151,
          25,
          [ "fun box with_generic_param[U: Any val](other: U): (T, U)"
            "A generic method with its own type parameter."])
        // no hover on capability keywords in type parameter constraints
        _HoverChecker(0, 32, [])   // trait _Generics[T: _Generics[T] box]
        _HoverChecker(5, 20, [])   // fun compare(that: box->T) -- arrow type
        _HoverChecker(7, 27, [])   // class _GenericsDemo[T: Any val]
        _HoverChecker(23, 32, [])  // fun with_generic_param[U: Any val]
        _HoverChecker(30, 26, [])  // class _GenericPair[A: Any val, ...]
        _HoverChecker(30, 38, [])  // class _GenericPair[..., B: Any val]
        _HoverChecker(54, 38, [])  // class _GenericContainer[T: Stringable val]
        _HoverChecker(64, 6, [])   // fun ref add -- receiver cap
        _HoverChecker(81, 27, [])  // actor _GenericActor[T: Any val]
        _HoverChecker(97, 20, [])  // be process[U: Any val]
        _HoverChecker(108, 22, []) // fun identity[T: Any val]
        _HoverChecker(115, 25, []) // fun create_pair[A: Any val, ...]
        _HoverChecker(115, 37, []) // fun create_pair[..., B: Any val]
        _HoverChecker(121, 19, []) // fun apply[T: Any val]
        ])

class \nodoc\ iso _HoverIntegrationCapKeywordTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/cap_keyword"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_cap_keyword.pony",
      [ // entity default cap: 'ref' in 'class ref _CapKeyword'
        _HoverChecker(0, 6, [])
        _HoverChecker(0, 8, [])
        // field type cap: 'val' in 'let _data: String val'
        _HoverChecker(7, 20, [])
        _HoverChecker(7, 22, [])
        // constructor receiver cap: 'ref' in 'new ref create()'
        _HoverChecker(9, 6, [])
        _HoverChecker(9, 8, [])
        // receiver and return type caps: 'fun val recv_val(): String val'
        _HoverChecker(12, 6, [])   // receiver val
        _HoverChecker(12, 8, [])
        _HoverChecker(12, 29, [])  // return type val
        _HoverChecker(12, 31, [])
        // receiver and parameter type caps: 'fun ref recv_ref(x: String val)'
        _HoverChecker(15, 6, [])   // receiver ref
        _HoverChecker(15, 8, [])
        _HoverChecker(15, 29, [])  // parameter type val
        _HoverChecker(15, 31, [])
        // receiver and arrow type caps: 'fun box arrow_type(x: box->String)'
        _HoverChecker(18, 6, [])   // receiver box
        _HoverChecker(18, 8, [])
        _HoverChecker(18, 24, [])  // arrow type box (viewpoint adaptation)
        _HoverChecker(18, 26, [])
        // local variable type cap: 'let local: String val'
        _HoverChecker(22, 22, [])
        _HoverChecker(22, 24, [])
        // iso receiver cap: 'fun iso iso_method()'
        _HoverChecker(25, 6, [])
        _HoverChecker(25, 8, [])
        // trn receiver cap: 'fun trn trn_method()'
        _HoverChecker(28, 6, [])
        _HoverChecker(28, 8, [])
        // tag receiver cap: 'fun tag tag_method()'
        _HoverChecker(31, 6, [])
        _HoverChecker(31, 8, [])
        // positive: method name resolves on same line as suppressed cap
        _HoverChecker(12, 10, ["fun val recv_val(): String val"])
        // positive: local var name resolves on same line as suppressed cap
        _HoverChecker(22, 10, ["let local: String val"])
        // positive: iso/trn/tag method names resolve
        _HoverChecker(25, 10, ["fun iso iso_method(): None"])
        _HoverChecker(28, 10, ["fun trn trn_method(): None"])
        _HoverChecker(31, 10, ["fun tag tag_method(): None"])])

class \nodoc\ iso _HoverIntegrationFieldDocstringTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/field_docstring"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_field_docstring.pony",
      [ // declaration site: let field with docstring
        _HoverChecker(
          1,
          6,
          ["let documented_field: String val"; "Has a docstring."])
        // declaration site: var field with default value and docstring
        _HoverChecker(5, 6, ["var counter: U32 val"; "Has a default value."])
        // usage site: docstring shown at reference
        _HoverChecker(
          11,
          4,
          ["let documented_field: String val"; "Has a docstring."])])

class \nodoc\ iso _HoverIntegrationLambdaTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/lambda"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_lambda.pony",
      [ // field with lambda type
        _HoverChecker(5, 6, ["let _callback: {(String val): None val} val"])
        // constructor parameter with lambda type
        _HoverChecker(7, 13, ["callback: {(String val): None val} val"])
        // local variable assigned a no-arg lambda (inferred type)
        _HoverChecker(11, 8, ["let f: {(): String} val"])
        // local variable assigned a lambda with parameters (inferred type)
        _HoverChecker(12, 8, ["let add: {(U32, U32): U32} val"])
        // method parameter with lambda type — declaration site
        _HoverChecker(15, 24, ["callback: {(U32 val): String val} val"])
        // method parameter with lambda type — usage site follows to declaration
        _HoverChecker(16, 4, ["callback: {(U32 val): String val} val"])
        // a lambda type and a lambda with type parameters
        _HoverChecker(18, 27, ["f: {[X: Any val](X, {[Y](Y)} val): X} val"])
        _HoverChecker(19, 8, ["let g: {[X: Any val](X): X} val"])
        // hover on a parameter type in a lambda type shows the parameter of
        // the compiler-added `apply` by its nice name
        _HoverChecker(5, 19, ["p1: String val"], ["$"])])

class \nodoc\ iso _HoverIntegrationUnwrittenNamesTest is UnitTest
  """
  The AST can have a name that isn't written in the source, such as `create` in
  a call of a constructor. The range of the hover is the name that's written
  there. A lambda type has no name, so its range is all of it.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/unwritten_names"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_unwritten_names.pony",
      [ _HoverChecker(
          6,
          29,
          ["new ref create"]
          where range = (6, 29, 6, 44))
        _HoverChecker(
          7,
          29,
          ["new ref create"]
          where range = (7, 29, 7, 44))
        _HoverChecker(
          8,
          12,
          ["new val create"]
          where range = (8, 12, 8, 15))
        _HoverChecker(
          9,
          17,
          ["new ref create"]
          where range = (9, 12, 9, 17))
        _HoverChecker(
          10,
          13,
          ["p1: String val"]
          where range = (10, 13, 10, 19))
        _HoverChecker(
          11,
          13,
          ["let resource"]
          where range = (11, 9, 11, 17))
        _HoverChecker(
          10,
          11,
          ["interface"]
          where range = (10, 11, 10, 26))
        _HoverChecker(
          10,
          33,
          ["new val create"]
          where range = (10, 33, 10, 34))
        _HoverChecker(
          11,
          42,
          ["new val create"]
          where range = (11, 42, 11, 46)) ])

class val _HoverChecker
  let _line: I64
  let _character: I64
  let _expected: Array[String] val
  let _not_expected: Array[String] val
  let _range: ((I64, I64, I64, I64) | None)

  new val create(
    line': I64,
    character': I64,
    expected: Array[String] val,
    not_expected: Array[String] val = recover val Array[String] end,
    range: ((I64, I64, I64, I64) | None) = None)
  =>
    _line = line'
    _character = character'
    _expected = expected
    _not_expected = not_expected
    _range = range

  fun lsp_method(): String =>
    Methods.text_document().hover()

  fun lsp_params(): (None | JSONObject) =>
    JSONObject.update(
      "position",
      JSONObject.update("line", _line).update("character", _character))

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    var ok = true
    try
      let value = JSONNav(res.result)("contents")("value").as_string()?
      if _expected.size() == 0 then
        ok = false
        h.log("Expected no hover result but got: " + res.string())
      else
        for s in _expected.values() do
          if not h.assert_true(
            value.contains(s),
            "Expected '" + s + "' in hover, got: " + value)
          then
            ok = false
          end
        end
      end
      match _range
      | (let sl: I64, let sc: I64, let el: I64, let ec: I64) =>
        let range = JSONNav(res.result)("range")
        ok = h.assert_eq[I64](sl, range("start")("line").as_i64()?) and ok
        ok =
          h.assert_eq[I64](sc, range("start")("character").as_i64()?) and ok
        ok = h.assert_eq[I64](el, range("end")("line").as_i64()?) and ok
        ok = h.assert_eq[I64](ec, range("end")("character").as_i64()?) and ok
      end
      for s in _not_expected.values() do
        if not h.assert_true(
          not value.contains(s),
          "Expected '" + s + "' NOT in hover, got: " + value)
        then
          ok = false
        end
      end
    else
      if _expected.size() > 0 then
        ok = false
        let expected_str: String val =
          recover val
            let s = String
            for e in _expected.values() do
              if s.size() > 0 then s.append(", ") end
              s.append("'"); s.append(e); s.append("'")
            end
            s
          end
        h.log("Hover returned null, expected: " + expected_str)
      end
    end
    ok

class \nodoc\ iso _HoverIntegrationInheritedLiteralTest is UnitTest
  """
  Hover on a captured variable inside an object literal written in a trait
  shows the trait's type for it, not one of the types a class that inherits
  the method gives it, whether the trait is written before or after those
  classes.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/inherited-literal"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_inherited_literal.pony",
      [_HoverChecker(17, 29, ["let x: (U8 val | String val)"])])
    _RunLspChecks(
      h,
      _server,
      "hover/_inherited_literal_hosts_first.pony",
      [_HoverChecker(15, 29, ["let x: (U8 val | String val)"])])

class \nodoc\ iso _HoverIntegrationSynthesizedEqTest is UnitTest
  """
  Hover on a primitive's `eq`, which the compiler synthesizes with a
  hygienic parameter name, shows the parameter as `that`.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/synthesized-eq"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_synthesized_eq.pony",
      [_HoverChecker(6, 19, ["eq(that: _SynthesizedEq"])])

class \nodoc\ iso _HoverIntegrationActorLiteralCaptureTest is UnitTest
  """
  Hover on a variable that an actor literal's field initialiser captures under
  a generated name, because a later field has the variable's name, shows the
  variable's name. A literal nested in the initialiser captures it again.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/actor-literal-capture"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_actor_literal_capture.pony",
      [ _HoverChecker(4, 19, ["k: U32 val"], ["$"])
        _HoverChecker(13, 21, ["k: U32 val"], ["$"])
        _HoverChecker(14, 21, ["k: U32 val"], ["$"])])

class \nodoc\ iso _HoverIntegrationIgnoredParameterTest is UnitTest
  """
  Hover on a lambda's `_` parameter, which gets a generated name, shows `_`.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/ignored-parameter"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_ignored_parameter.pony",
      [_HoverChecker(5, 35, ["_: U32 val"], ["$"])])

class \nodoc\ iso _HoverIntegrationTypeFormsTest is UnitTest
  """
  Hover shows both sides of a viewpoint type, capability sets, `^`, `!`, the `?`
  of a partial method, default values, and guards.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/type_forms"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_type_forms.pony",
      [ _HoverChecker(2, 6, ["class _TypeForms[A]\n"])
        _HoverChecker(11, 6, ["fun box get(): this->A\n"])
        _HoverChecker(13, 6, ["fun box with_box(x: box->A)"])
        _HoverChecker(15, 6, ["fun box param[B: String #read](x: B->A)"])
        _HoverChecker(
          17, 6, ["fun box right[B: String #read](x: this->B->A)"])
        _HoverChecker(
          19,
          6,
          [ "fun box sets[B: Any #send, C: Any #share, D: Any #alias, " +
              "E: Any #any]()" ])
        _HoverChecker(21, 6, ["fun box ephemeral(a: A): (A^ | String iso^)\n"])
        _HoverChecker(23, 6, ["fun box ephemeral_alias(x: _Text): _Text^\n"])
        _HoverChecker(25, 6, ["fun box alias(x: A!, y: String iso!)"])
        _HoverChecker(27, 6, ["fun box partial(): this->A ?\n"])
        _HoverChecker(29, 6, ["new ref partial_create() ?\n"])
        _HoverChecker(32, 8, ["let text: String iso\n"])
        _HoverChecker(33, 8, ["let same: A!\n"])
        _HoverChecker(35, 6, ["fun box lambda(f: {(this->A!): A^} box)"])
        _HoverChecker(37, 7, ["fun @bare()"])
        _HoverChecker(
          39,
          6,
          [ "fun box defaults[B: Any #share = String]" +
              "(x: U32 val = 1 + 2, y: String val = \"a, b\")" ])
        _HoverChecker(39, 39, ["x: U32 val = 1 + 2\n"])
        _HoverChecker(
          44,
          6,
          [ "fun box guarded[B: Any val, C: Any val](): U8 val " +
              "iftype B <: U8 val and C <: U16 val ?\n" ])
        _HoverChecker(
          47,
          6,
          ["iftype B <: U16 val or B <: U32 val ?\n"])
        // A call shows the version without a guard.
        _HoverChecker(
          50,
          26,
          ["fun box guarded[B: Any val, C: Any val](): U8 val ?\n"])
        _HoverChecker(
          52,
          6,
          ["class _TypeDefaults[A: Any #share = String, B = U8]\n"])
        // `V^->T` in `_Viewer`, with `A->B` as `V` and `C` as `T`.
        _HoverChecker(
          59,
          16,
          ["fun box view(x: ((A->B^)->C | None val) = None)"])
        // `V!`, `V^`, and `box->V!` in `_Modified`, with `A->B` as `V`.
        _HoverChecker(
          67, 22, ["fun box alias(x: ((A->B)! | None val) = None)"])
        _HoverChecker(68, 28, ["fun box ephemeral(): (A->B)^ ?\n"])
        _HoverChecker(
          69,
          21,
          ["fun box view(x: (box->(A->B)! | None val) = None)"])
        _HoverChecker(71, 8, ["let y: (A->B)!\n"])
        _HoverChecker(84, 8, ["let twice: ((iso^->A)!)!\n"])
        _HoverChecker(
          86, 6, ["class _EphemeralSets[A: Any #send*, B: Any #any*]\n"])
        _HoverChecker(
          87, 6, ["fun box alias(x: A!, y: (B! | None val)): Array[A!] ref"])
        _HoverChecker(89, 6, ["fun box ephemeral(x: {(): B^} ref)"])
        _HoverChecker(91, 6, ["fun box direct(): (B^ | None val) ?\n"])
        _HoverChecker(
          93,
          6,
          [ "class _SetsWithoutAType[A: #send, " +
              "B: (_Item #any & #share), C]\n" ])
        // The type that the compiler makes for `#send` isn't shown.
        _HoverChecker(93, 27, [])
        _HoverChecker(100, 17, [])
        _HoverChecker(100, 37, ["A: (#any* & #send^)\n"])
        _HoverChecker(103, 37, ["A: (#any* & #share)\n"])
        _HoverChecker(106, 6, ["fun box written(x: A val, y: B): B tag ?\n"])
        _HoverChecker(
          108,
          6,
          ["fun box ephemeral(x: B, y: Array[A tag] ref): A iso^ ?\n"])
        _HoverChecker(
          119,
          8,
          [ "let direct: this((this->_DispatchThisItem ref | " +
              "_DispatchThisItem val))->String ref\n" ])
        _HoverChecker(
          120,
          14,
          [ "s: this(.> (outer this->_DispatchThisItem ref | " +
              "_DispatchThisItem val))->String ref\n" ])])

class \nodoc\ iso _HoverIntegrationLocalInitialiserTest is UnitTest
  """
  The compiler can add the type of a local variable at the position of its
  initialiser, and it adds a capture at the type after `as`. A request there is
  for the written code.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/local_initialiser"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_local_initialiser.pony",
      [ _HoverChecker(4, 15, ["let _text: String ref"])
        _DefinitionChecker(
          4, 15, [("_local_initialiser.pony", (1, 2), (1, 32))])
        _DefinitionChecker(
          8, 14, [("_local_initialiser.pony", (0, 0), (11, 56))])
        // the variable of a `for`
        _TypeDefinitionChecker(
          11, 8, [("_local_initialiser.pony", (0, 0), (11, 56))]) ])

class \nodoc\ iso _HoverIntegrationUnwrittenTokensTest is UnitTest
  """
  There is no hover on the keyword of a declaration, on a capability, or after a
  name. The compiler gives a type without a capability its default one, and the
  variable of a `for`, a `with` or a capture is a declaration without a keyword.
  There is a hover on each character of such a name.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/unwritten_tokens"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_unwritten_tokens.pony",
      [ // `is _Named`
        _HoverChecker(0, 26, ["interface _Named"])
        // `let plain: String`: keyword, name, type
        _HoverChecker(1, 2, [])
        _HoverChecker(1, 4, [])
        _HoverChecker(1, 6, ["let plain: String val"])
        _HoverChecker(1, 13, ["class String"])
        _HoverChecker(1, 15, ["class String"])
        // a type argument
        _HoverChecker(2, 20, ["interface _Named"])
        // `fun name(): String`
        _HoverChecker(4, 4, [])
        _HoverChecker(4, 14, ["class String"])
        // the variables of a `for`
        _HoverChecker(7, 8, ["let word: String val"])
        _HoverChecker(7, 11, ["let word: String val"])
        _HoverChecker(10, 9, ["let index: U8 val"])
        _HoverChecker(10, 16, ["let other: String val"])
        // the variable of a `with`
        _HoverChecker(13, 9, ["let guard: _Guard ref"])
        // a capture
        _HoverChecker(18, 22, ["var value: String val"])
        // `fun box name`: the capability
        _HoverChecker(21, 6, [])
        _HoverChecker(21, 8, [])
        // names that start like a keyword
        _HoverChecker(30, 8, ["let letter: U8 val"])
        _HoverChecker(36, 22, ["var variable: String val"])
        // after a short name: `in`, `=`, and the `]` and `,` after a type
        _HoverChecker(31, 8, ["let x: U8 val"])
        _HoverChecker(31, 10, [])
        _HoverChecker(32, 9, ["let g: _Guard ref"])
        _HoverChecker(32, 11, [])
        _HoverChecker(29, 22, ["primitive U8"])
        _HoverChecker(29, 24, [])
        _HoverChecker(29, 25, [])
        // the `~` of a partial application, which has a variable of its own
        _HoverChecker(35, 17, [])
        // a lambda type without a capability
        _HoverChecker(38, 21, ["interface"])
        _HoverChecker(38, 30, [])
        // `dispose` in a partial application
        _HoverChecker(39, 21, ["be tag dispose()"]) ])

class \nodoc\ iso _HoverIntegrationCapturesTest is UnitTest
  """
  A variable that a `match` captures has the hover of a local variable. A type
  parameter shows its constraint, which can be another one in an `iftype`.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "hover/integration/captures_and_type_params"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "hover/_captures_and_type_params.pony",
      [ // type parameters: declarations, and references in types
        _HoverChecker(0, 18, ["A: Stringable val"])
        _HoverChecker(0, 37, ["B: Any val = U8"])
        _HoverChecker(1, 19, ["A: Stringable val"])
        _HoverChecker(1, 20, [])
        _HoverChecker(3, 20, ["A: Stringable val"])
        _HoverChecker(6, 15, ["C: A"])
        // in the condition and the body of an `iftype`, and in a guard
        _HoverChecker(7, 11, ["A: (Stringable val & String val)"])
        _HoverChecker(8, 16, ["A: (Stringable val & String val)"])
        _HoverChecker(11, 30, ["A: (Stringable val & String val)"])
        // variables that a `match` captures: `let`, declaration, reference
        _HoverChecker(19, 6, [])
        _HoverChecker(19, 10, ["let text: String val"])
        _HoverChecker(19, 26, ["let text: String val"])
        _HoverChecker(20, 10, ["let x: U8 val"])
        _HoverChecker(20, 11, [])
        _HoverChecker(23, 30, ["let second: U8 val"])
        _HoverChecker(23, 45, ["let first: String val"])
        // the space after the `let`, and the `)` after a capture
        _HoverChecker(19, 9, [])
        _HoverChecker(25, 26, [])
        // There is no name at the `<:`.
        _DefinitionChecker(7, 13, []) ])
