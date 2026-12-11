// When a primitive's finaliser allocates objects whose finalisers allocate
// more such objects, in smaller size classes, all of those finalisers run
// (#7455).
//
// P's finaliser allocates an X. X's finaliser allocates a Y, whose finaliser
// allocates a Z: three different small size classes, each smaller than the
// last. Z's finaliser is the last link, and it sets the exit code to 0.
use @pony_exitcode[None](code: I32)

// In the 32-byte size class.
class Z
  var a: U64 = 1

  fun _final() =>
    @pony_exitcode(0)

// In the 64-byte size class.
class Y
  var a: U64 = 0
  var b: U64 = 0
  var c: U64 = 0
  var d: U64 = 0
  var e: U64 = 0
  var f: U64 = 0

  fun _final() =>
    Z

// In the 128-byte size class.
class X
  var a: U64 = 0
  var b: U64 = 0
  var c: U64 = 0
  var d: U64 = 0
  var e: U64 = 0
  var f: U64 = 0
  var g: U64 = 0
  var h: U64 = 0
  var i: U64 = 0
  var j: U64 = 0
  var k: U64 = 0
  var l: U64 = 0
  var m: U64 = 0

  fun _final() =>
    Y

primitive P
  fun _final() =>
    X

actor Main
  new create(env: Env) =>
    @pony_exitcode(1)
