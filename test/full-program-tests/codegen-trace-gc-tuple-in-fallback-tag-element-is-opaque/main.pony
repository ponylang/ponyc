use "lib:codegen-trace-additional"

use @gc_foreign_has_object[Bool](target: Any tag, addr: USize)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// G is used with types that ponyc can't compare (Two and Three below), so the
// program takes the fallback in tracing. Main keeps a C ref and sends it as a C
// tag to a Holder, which stores it in a tuple. The element beside the C tells
// that it's in the tuple member that holds a C tag. Main can change the C's
// field, so the Holder's garbage collector must not read it.
//
// The last check is a control: its Holder has a C val that it can read, so the
// field has to be found.

class G[A]

class val X
class val Y

class C
  var s: String ref = String
  new create() => None

class Keep
  // Keeps the objects that the Holders have as tag.
  let _all: Array[C] = _all.create()

  fun ref apply(): C =>
    let c = C
    _all.push(c)
    c

interface tag Store
  be take(c: C tag, addr: USize)

actor Holder[T: Any #any]
  let _main: Main
  let _name: String
  let _make: {(C tag): T^} val
  let _values: Array[T] = _values.create()

  new create(main: Main, name: String, make: {(C tag): T^} val) =>
    _main = main
    _name = name
    _make = make

  be take(c: C tag, addr: USize) =>
    _values.push(_make(c))
    @pony_triggergc(@pony_ctx())
    after_gc(addr)

  be after_gc(addr: USize) =>
    _main.result(_name, @gc_foreign_has_object(this, addr), _values.size())

actor Control
  let _main: Main
  var _value: ((None, C val) | (U8, C tag) | None) = None

  new create(main: Main) => _main = main

  be take(c: C val, addr: USize) =>
    _value = (None, c)
    @pony_triggergc(@pony_ctx())
    after_gc(addr)

  be after_gc(addr: USize) =>
    _main.result("control", @gc_foreign_has_object(this, addr),
      if _value is None then 0 else 1 end)

type T0 is ((None, C val) | (U8, C tag) | None)
type T1 is (((U8 | None), C val) | (U8, C tag) | None)
type T2 is ((None, C iso) | (U8, C tag) | None)
type T3 is ((None, C ref) | (U8, C tag) | None)
type T4 is ((None, C box) | (U8, C tag) | None)
type T5 is ((U8, C tag) | (None, C val) | None)
type T6 is ((None, Any val) | (U8, Any tag) | None)
type T7 is ((None, (C val, Bool)) | (U8, (C tag, Bool)) | None)
type T8 is (((U8 | None), C val) | (U8, C tag))
type T9 is ((X val, C val) | (Y val, C tag) | None)

actor Main
  let _env: Env
  let _keep: Keep = Keep
  let _stores: Array[Store] = _stores.create()
  var _next: USize = 0

  new create(env: Env) =>
    _env = env
    G[Two]
    G[Mid]
    G[Three]
    _stores.push(Holder[T0](this, "val beside tag",
      {(c) => (U8(1), c) }))
    _stores.push(Holder[T1](this, "a shared sibling type",
      {(c) => (U8(1), c) }))
    _stores.push(Holder[T2](this, "iso beside tag",
      {(c) => (U8(1), c) }))
    _stores.push(Holder[T3](this, "ref beside tag",
      {(c) => (U8(1), c) }))
    _stores.push(Holder[T4](this, "box beside tag",
      {(c) => (U8(1), c) }))
    _stores.push(Holder[T5](this, "the tag member first",
      {(c) => (U8(1), c) }))
    _stores.push(Holder[T6](this, "Any",
      {(c) => (U8(1), c) }))
    _stores.push(Holder[T7](this, "a nested tuple",
      {(c) => (U8(1), (c, true)) }))
    _stores.push(Holder[T8](this, "a union without None",
      {(c) => (U8(1), c) }))
    _stores.push(Holder[T9](this, "class siblings",
      {(c) => (Y, c) }))
    start()

  fun ref start() =>
    try
      let store = _stores(_next)?
      let c = _keep()
      store.take(c, digestof c.s)
    else
      let c: C val = recover val C end
      Control(this).take(c, digestof c.s)
    end
    _next = _next + 1

  be result(name: String, reads_field: Bool, size: USize) =>
    _env.out.print(name + ": " + if size != 1 then "not stored"
      elseif reads_field then "read" else "not read" end)
    if _next <= _stores.size() then start() end

// The types below have guard() because TwoGuard has an iftype guard. Without
// it, ponyc can compare all of them, and this program no longer tests types
// that ponyc can't compare.
interface TwoGuard
  fun guarded[TG: Any val](): (U8 | None)
  fun guarded[TG: Any val](): U8 iftype TG <: U8

// Two and Three are one type, but comparing them takes ponyc too many steps. It
// can compare each with Mid. A generic type with all three as its type argument
// makes the program take the fallback in tracing (takes_fallback in
// gentrace.c).
interface Mid
  fun turn(): Mid
  fun swap(): Mid
  fun guard(): TwoGuard

interface R5[V0, V1, V2, V3, V4]
  fun turn(): R5[V1, V2, V3, V4, V0]
  fun swap(): R5[V1, V0, V2, V3, V4]
  fun guard(): TwoGuard

interface R3[V0, V1, V2]
  fun turn(): R3[V1, V2, V0]
  fun swap(): R3[V1, V0, V2]
  fun guard(): TwoGuard

type Two is R5[U8, U16, U32, U64, U128]
type Three is R3[U8, U16, U32]
