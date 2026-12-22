"""
Test fixtures for exercising LSP signature help functionality.

This module provides test cases for manual and automated testing of
textDocument/signatureHelp provided by the Pony language server. Signature
help shows a method's parameter list with the active parameter highlighted
as you type arguments inside a call expression.

To manually test signature help:
1. Open the lsp/test/workspace directory as a project in your editor.
2. Save this file to ensure the language server has compiled it.
3. Open this file while the Pony language server is active.
4. Place your cursor inside any of the call expressions in `_SigUser.apply`
   and trigger signature help (typically via a keyboard shortcut or by typing
   `(` or `,`).

Expected signature help behaviour per call in `_SigUser.apply`:

  `_SigTarget(0)` — constructor call
    - Signature: `new create(v: U32)`
    - Cursor on `0`: activeParameter=0, parameter `v: U32` highlighted

  `_SigTarget(0).simple(42)` — single-parameter method with docstring
    - Signature: `fun box simple(x: U32): U32`
    - Cursor on `42`: activeParameter=0, parameter `x: U32` highlighted
    - Documentation popup shows: "Returns x plus the stored value."

  `_SigTarget(0).multi(1, "hello", true)` — multi-parameter method
    - Signature: `fun box multi(a: U8, b: String val, c: Bool): None`
    - Cursor on `1`: activeParameter=0, parameter `a: U8` highlighted
    - Cursor on `"hello"`: activeParameter=1, `b: String val` highlighted
    - Cursor on `true`: activeParameter=2, parameter `c: Bool` highlighted

  `_SigTarget(0).no_args()` — zero-parameter method
    - Signature: `fun box no_args(): U32`
    - No parameter highlighted (empty parameters list)

Note: because the server compiles on save (not on every keystroke), signature
help reflects the last saved state of the file. The popup will not appear
until the file has been saved at least once after opening.
"""

class _SigTarget
  let _value: U32

  new create(v: U32) =>
    _value = v

  fun box simple(x: U32): U32 =>
    """
    Returns x plus the stored value.
    """
    x + _value

  fun box multi(a: U8, b: String val, c: Bool): None =>
    None

  fun box no_args(): U32 =>
    _value

class _SigUser
  fun apply() =>
    _SigTarget(0).simple(42)
    _SigTarget(0).multi(1, "hello", true)
    _SigTarget(0).no_args()
    _SigTarget(0).multi( // a multi line call
      1,
      "hello",
      true)
    _SigTarget(_SigTarget(0).simple(1)).multi(2, "nested", false)

actor _SigActor
  be greet(name: String, count: U32) =>
    None

class _BeUser
  """
  Exercises signature help on a `be` (behaviour) call.

  To test: place the cursor inside `a.greet("hello", 1)` and trigger
  signature help (keyboard shortcut or type `(` or `,`).

  Expected for `a.greet("hello", 1)`:
    - Signature: `be greet(name: String val, count: U32 val)`
    - Cursor on `"hello"`: activeParameter=0, `name: String val` highlighted
    - Cursor on `1`: activeParameter=1, `count: U32 val` highlighted
  """
  fun apply(a: _SigActor tag) =>
    a.greet("hello", 1)

primitive _GenericSigPrimitive
  fun box typed[T: Any val](x: T, y: T): T =>
    x

class _GenericSigUser
  """
  Exercises signature help on a generic method call with explicit type args.

  To test: place the cursor on either `_n` inside
  `_GenericSigPrimitive.typed[U32](_n, _n)` and trigger signature help.

  Expected for `typed[U32](_n, _n)`:
    - Signature: `fun box typed[T: Any val](x: T, y: T): T`
    - Cursor on first `_n`: activeParameter=0, `x: T` highlighted
    - Cursor on second `_n`: activeParameter=1, `y: T` highlighted
  """
  let _n: U32 = 1

  fun apply() =>
    _GenericSigPrimitive.typed[U32](_n, _n)

class _NamedArgUser
  """
  Exercises signature help with named arguments (`where` syntax).

  To test: place the cursor inside either call in `apply` and trigger
  signature help.

  After typecheck the compiler resolves named args into positional order, so
  named-arg VALUES behave like positional args and get correct highlighting.
  Named-arg NAMES (the identifiers before `=`) return no signature help.

  Expected:
    `_SigTarget(0).multi(where a = U8(1), b = "hello", c = false)`:
      - Cursor on `b` (named-arg name): no signature help.
      - Cursor on `"hello"` (value for `b`): activeParameter=1,
        `b: String val` highlighted.
    `_SigTarget(0).multi(1 where b = "hello", c = false)`:
      - Cursor on `"hello"` (value for `b`): activeParameter=1,
        `b: String val` highlighted.
      - Cursor on `b` (named-arg name): no signature help.
  """
  fun apply() =>
    _SigTarget(0).multi(where a = U8(1), b = "hello", c = false)
    _SigTarget(0).multi(1 where b = "hello", c = false)

trait _SigInheritedGeneric
  fun box picked[R: Any val](x: R): R =>
    x

class _SigInheritedHolder[R: Any val] is _SigInheritedGeneric

class _InheritedGenericSigUser
  """
  Exercises signature help on a generic method inherited from a trait by a
  class that has a type parameter with the same name as the method's.

  To test: place the cursor on `7` inside
  `_SigInheritedHolder[None].picked[U32](7)` and trigger signature help.

  Expected: `fun box picked[R: Any val](x: R): R`, with the name
  written in the trait.
  """
  fun apply() =>
    _SigInheritedHolder[None].picked[U32](7)

primitive _SigSynthesizedEq

class _SynthesizedEqSigUser
  """
  Exercises signature help on a primitive's `eq`, which the compiler
  synthesizes with a hygienic parameter name.

  To test: place the cursor on `_s` inside `_SigSynthesizedEq.eq(_s)` and
  trigger signature help.

  Expected: `fun box eq(that: _SigSynthesizedEq val): Bool val`.
  """
  let _s: _SigSynthesizedEq = _SigSynthesizedEq

  fun apply() =>
    _SigSynthesizedEq.eq(_s)

class _LambdaTypeSigUser
  """
  Exercises signature help on a call through a lambda type, whose `apply`
  the compiler adds with hygienic parameter names.

  To test: place the cursor on `2` inside `cb(1, 2)` and trigger signature
  help.

  Expected: `fun box apply(p1: U32 val, p2: U16 val): Bool val`, with
  `p2: U16 val` highlighted.
  """
  fun apply(cb: {(U32, U16): Bool}): Bool =>
    cb(1, 2)

class _ReorderedArgUser
  """
  Exercises signature help on `where` arguments that are not in parameter
  order.

  To test: place the cursor inside the calls in `apply` and trigger signature
  help.

  Expected:
    `multi(where c = true, b = "hello", a = 1)`:
      - Cursor on `true`: activeParameter=2, `c: Bool val` highlighted.
      - Cursor on `"hello"`: activeParameter=1, `b: String val` highlighted.
      - Cursor on `1`: activeParameter=0, `a: U8 val` highlighted.
      - Cursor on `b` (named-arg name): no signature help.
    `multi(where c = _SigTarget(0).simple(1).eq(1), a = 1, b = "x")`:
      - Cursor on `simple`: `multi`, activeParameter=2.
    `multi(1 where c = true, b = "hello")`:
      - Cursor on `1`: activeParameter=0, `a: U8 val` highlighted.
  """
  fun apply() =>
    _SigTarget(0).multi(where c = true, b = "hello", a = 1)
    _SigTarget(0).multi(where c = _SigTarget(0).simple(1).eq(1), a = 1, b = "x")
    _SigTarget(0).multi(1 where c = true, b = "hello")

primitive _DefaultRightOfCall
  """
  Exercises signature help on a call to a method whose first parameter has a
  default value. The default is written on the same line as the call, to its
  right.

  To test: place the cursor on `5` and trigger signature help.

  Expected: `fun box target(a: U32 val, b: U32 val): U32 val`, with
  `b: U32 val` highlighted.
  """
  fun apply(): U32 => target(where b = 5) fun target(a: U32 = 1, b: U32): U32 =>
    a + b

class _CompilerBuiltCallUser
  """
  Exercises signature help on partial application and partial operators, which
  the compiler turns into calls that are not in the source.

  To test: place the cursor on each position below and trigger signature help.

  Expected:
    `target~multi(1)`, cursor on `target`: no signature help.
    `n +? n`, cursor on `?`: no signature help.
    `target.simple(n -? n)`, cursor on `?`: `simple`, activeParameter=0.
  """
  fun apply(target: _SigTarget, n: U32) ? =>
    target~multi(1)
    n +? n
    target.simple(n -? n)

class _OperatorArgUser
  """
  Exercises signature help on a first argument that is an `is`, `isnt`, `as` or
  `=` expression.

  To test: place the cursor on the left side of each expression and trigger
  signature help.

  Expected: `_take`, with activeParameter=0.
  """
  fun ref _take(a: Any val, b: U32) =>
    None

  fun ref apply(n: (U32 | None), m: U32) ? =>
    var v: U32 = 0
    _take(n is None, m)
    _take(n as U32, m)
    _take(v = m, m)
    _take(n isnt None, m)

class _PartialMethods
  """
  Exercises signature help on a partial constructor and a partial method.

  To test: place the cursor on each number in `apply` and trigger signature help.

  Expected: `create` and `maybe`, both with ` ?` at the end.
  """
  new create(a: U32) ? =>
    if a == 0 then error end

  fun maybe(a: U32): String iso^ ? =>
    if a == 0 then error else recover String end end

  fun apply() ? =>
    _PartialMethods(1)?.maybe(2)?

class _LambdaCaller[A]
  """
  Exercises signature help on calls to a lambda and to a bare function.

  To test: place the cursor on `_a` in the last line of `apply`, or on `1` in
  `call_bare`, and trigger signature help.

  Expected: `this->A!` as the type of the lambda's parameter, and `@bare`.
  """
  let _a: A

  new create(a: A) => _a = consume a

  fun apply(f: {(this->A!): U32} box): U32 =>
    f(_a)

  fun @bare(a: U32) => None

  fun call_bare() => bare(1)
