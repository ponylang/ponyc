// Main comes before Holder, so its uses of the fields are checked before the
// unions in the fields' types lose their redundant members. (U8 | U8) is stored
// as a U8.
use @pony_exitcode[None](code: I32)

interface A
  fun a() => None

interface C
  fun c(): U32

class X
  let _c: U32
  new create(c': U32) => _c = c'
  fun c(): U32 => _c

actor Main
  new create(env: Env) =>
    let h: Holder = Holder
    let old = h.x = X(7)
    let small = h.small = 9
    let pair = h.pair = (3, 4)

    if (old.c() != 5) or (h.x.c() != 7) or (h.fixed.c() != 6) then
      @pony_exitcode(1)
    elseif (small != 1) or (h.small != 9) or (h.after != 2) then
      @pony_exitcode(2)
    elseif (pair._2 != 2) or (h.pair._1 != 3) or (h.pair._2 != 4) then
      @pony_exitcode(3)
    elseif not h.nested_is(1, 2, 3) then
      @pony_exitcode(6)
    elseif h.inner.text != "text" then
      @pony_exitcode(4)
    elseif Generic[U8](8).value != 8 then
      @pony_exitcode(5)
    end

    // The union is in a tuple, and the field after it has to keep its value.
    let nested = h.nested = (9, 10)
    if (nested._1 != 1) or (h.nested._1 != 9) or not h.nested_is(9, 10, 3) then
      @pony_exitcode(7)
    end

class Holder
  var x: ((A & C) | C) = X(5)
  let fixed: (C | (A & C)) = X(6)
  var small: (U8 | U8) = 1
  let after: U8 = 2
  var pair: ((U8, U16) | (U8, U16)) = (1, 2)
  var nested: ((U8 | U8), U8) = (1, 2)
  let after_nested: U8 = 3
  embed inner: Inner = Inner

  // The types in here lose their redundant members with the fields'.
  fun nested_is(a: U8, b: U8, after': U8): Bool =>
    (nested._1 == a) and (nested._2 == b) and (after_nested == after')

class Inner
  let text: (String | String val) = "text"

class Generic[T: U8]
  let value: (T | T)
  new create(v: T) => value = v
