// A call through a trait, union or intersection that omits an argument converts
// the arguments that it has, the default arguments and the result as a call
// with all the arguments does: numbers, tuples and boxed values.

trait _Values
  fun sum(a: U8, b: (U64 | None) = None, c: (U32, U8) = (0, 0)): (U64 | None)
  fun pair(a: (U8, U64), b: U16 = 0): (Any val, Any val)
  fun part(a: U64 = 0): U64 ?

class _Same is _Values
  new create() => None
  fun sum(a: U8, b: (U64 | None) = 100, c: (U32, U8) = (10, 1))
    : (U64 | None)
  =>
    match b
    | let b': U64 => a.u64() + b' + c._1.u64() + c._2.u64()
    end
  fun pair(a: (U8, U64), b: U16 = 7): (Any val, Any val) => (a._2, b)
  fun part(a: U64 = 1): U64 ? => if a == 1 then error end; a

class _Wider is _Values
  new create() => None
  fun sum(a: (U8 | None), b: (U64 | None) = 200, c: Any val = U32(5)): U64 =>
    let c' = match c
    | let x: U32 => x.u64()
    | (let x: U32, let y: U8) => x.u64() + y.u64()
    else
      1000
    end
    let a' = match a | let x: U8 => x.u64() else 1000 end
    match b | let b': U64 => a' + b' + c' else 1000 end
  fun pair(a: (Any val, Any val), b: Any val = "b"): (U64, String) =>
    (match a._2 | let x: U64 => x else 0 end,
      match b | let x: String => x | let x: U16 => x.string() else "?" end)
  // It has no `?`, but the call through the trait does.
  fun part(a: U64 = 2): U64 => a

interface _WideResult
  fun get(x: U8 = 0): (U8 | String)
interface _NarrowResult
  fun get(x: U8 = 0): U8
class _Get
  new create() => None
  fun get(x: U8 = 42): U8 => x

// As above, but the calls on one member come first.
interface _WideFirst
  fun text(x: U8 = 0): (U8 | String)
interface _NarrowFirst
  fun text(x: U8 = 0): String
class _Text
  new create() => None
  fun text(x: U8 = 43): String => x.string()

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    for v in [as _Values: _Same; _Wider].values() do
      _print("sum", v.sum(1))
      _print("sum with c", v.sum(1 where c = (3, 4)))
      _print("sum with b", v.sum(1, None))
      (let first, let second) = v.pair((1, 2))
      _print("pair", first)
      _print("pair", second)
      _print("part", try v.part()? else "error" end)
    end

    // The two members give different types for the result.
    let both: (_WideResult & _NarrowResult) = _Get
    let both': (_NarrowResult & _WideResult) = _Get
    let narrow: _NarrowResult = _Get
    let wide: _WideResult = _Get
    _print("both", both.get())
    _print("both", both'.get())
    _print("narrow", narrow.get())
    _print("wide", wide.get())

    let narrow_first: _NarrowFirst = _Text
    let wide_first: _WideFirst = _Text
    _print("narrow first", narrow_first.text())
    match wide_first.text()
    | let s: String => _print("wide first, a String", s)
    | let n: U8 => _print("wide first, a U8", n)
    end
    let after: (_WideFirst & _NarrowFirst) = _Text
    let after': (_NarrowFirst & _WideFirst) = _Text
    _print("after", after.text())
    _print("after", after'.text())

  fun _print(what: String, x: Any val) =>
    let s = match x
    | let y: Stringable val => y.string()
    else
      "?".clone()
    end
    _env.out.print(what + ": " + consume s)
