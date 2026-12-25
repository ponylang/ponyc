use @printf[I32](fmt: Pointer[U8] tag, ...)

class _SrExpressions
  var x: U8 = 0

  fun ref blocks(n: U8) =>
    if n == 1 then x = n end
    while n == 2 do x = n end
    match n | 1 => x = n end
    try x = n +? 1 end
    try x = n +? 2 then x = 3 end

  fun operators(n: U8): Bool =>
    (-n + (n * 2)) == 1

  fun ref apply_and_update(s: Array[U8]) ? =>
    s(0)? = s(1)?

  fun create_left_out(): USize =>
    _SrExpressionsTarget.size() + Array[U8].size()

  fun arrays(n: U8) =>
    let a = [ n + 1; n + 2 ]
    let b = [as U8: n + 1; n]

  fun partial_application(n: U8) =>
    let f = this~operators(n + 1)

  fun captured(target: _SrExpressionsTarget) =>
    let f = {() => target(1) }

primitive _SrExpressionsTarget
  fun apply(n: U8) => None
  fun size(): USize => 1
  fun update(key: String, value: U8) => None

class _SrExpressionsNone
  var x: (U8 | None) = 0

  fun ref blocks(n: U8) =>
    if n == 1 then x = None end
    match n | 1 => x = n | 2 => x = None end
    try error else x = None end
    if n == 1 then x = n; None end
    if n == 1 then after(None) end

  fun after(a: (U8 | None)) => None

  fun after_a_literal(s: Array[String] ref): String =>
    let r = try s.shift()? else "" end
    r

class _SrExpressionsCalls
  var array: Array[U8] = []

  fun ref calls(target: _SrExpressionsTarget, n: U8, x: (U8 | None)) ? =>
    target("a") = n + 1
    @printf("%d".cstring(), n)
    let a = U8(n) + 1
    let b = x as U8
    let c = "a" + "b"
    let d = __loc.line()
    lambda({(k) => k + 1 })
    for i in array.values() do None end

  fun lambda(f: {(U8): U8}) => None

actor _SrExpressionsActor
  new create(n: U8) => None

  be apply(n: U8) => None

  fun calls(a: _SrExpressionsActor, n: U8) =>
    a(n + 1)
    _SrExpressionsActor(n) .> apply(n)

class _SrExpressionsLiterals
  let field: Any ref =
    object
      let first: U8 =
        if true then 1 else 2 end
      fun get(): U8 => first
    end

  new create() => None
  new other() => None

  fun takes(f: {(U8): U8}) => None

  fun literals[A: Any val](n: U8, f: {(U8): U8} val) =>
    let empty: Array[U8] = []
    let typed = [as {(U8): U8} val: f]
    let condition = iftype A <: Stringable val then true else false end
    for i in [as U8: n; n].values() do None end
    takes({(k) => k + 1 })
    object
      let second: U8 =
        if true then 1 else 2 end
      fun get(): U8 => second
    end

class _SrExpressionsInferred
  fun inferred(x: (U8 | None), pair: ((U8, U16) | None), array: Array[U8]) ? =>
    let case = match x | let number: U8 => "a" | None => "b" end
    let lambda = {(n: U8): U8 => n }
    let literal = object fun apply(): U8 => 1 end
    for i in array.values() do i.string(); i else U8(1) end
    let defaults = array.read_u8(0)?
    let tuple = pair as (U8, U16)
    let joined = "a" + "b" + defaults.string()

class _SrExpressionsLoops
  fun loops(array: Array[U8]) =>
    for _ in array.values() do None end
    with guard = _SrExpressionsGuard do guard.size() end
    with (left, right) = (_SrExpressionsGuard, _SrExpressionsGuard) do
      left.size()
    end

class _SrExpressionsGuard
  new ref create() => None
  fun size(): U8 => 1
  fun dispose() => None
