// When an actor is reaped, its objects' finalisers run, and so do the
// finalisers of the objects they allocate, in smaller size classes (#7455).
//
// Each A holds an X. X's finaliser allocates a Y, whose finaliser allocates a
// Z: three different small size classes, each smaller than the last. A also
// holds W objects in Z's size class, so that size class has chunks of its own.
// A finaliser that ran only after the actor's heap freed them would allocate
// into freed memory. With --ponynoblock, an A is reaped once it has no
// messages and no references. The program exits with 0 if every X, Y and Z
// finaliser ran, with 2 if some A's finaliser never ran, and with 1 otherwise.
use "collections"
use "lib:finaliser-allocates-while-actor-destroyed-additional"

use @pony_exitcode[None](code: I32)
use @finaliser_alloc_count_a[None]()
use @finaliser_alloc_count_x[None]()
use @finaliser_alloc_count_y[None]()
use @finaliser_alloc_count_z[None]()
use @finaliser_alloc_all_reaped[Bool](expected: USize)
use @finaliser_alloc_all_ran[Bool](expected: USize)

primitive _Count
  fun apply(): USize => 1000

// In the 32-byte size class, like Z.
class W
  var a: U64 = 0

// In the 32-byte size class.
class Z
  var a: U64 = 1

  fun _final() =>
    @finaliser_alloc_count_z()

// In the 64-byte size class.
class Y
  var a: U64 = 0
  var b: U64 = 0
  var c: U64 = 0
  var d: U64 = 0
  var e: U64 = 0
  var f: U64 = 0

  fun _final() =>
    @finaliser_alloc_count_y()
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
    @finaliser_alloc_count_x()
    Y

actor A
  var _x: (X | None) = None
  embed _ws: Array[W] = Array[W]

  be go() =>
    _x = X
    for i in Range[USize].till(0, 10) do _ws.push(W) end

  fun _final() =>
    @finaliser_alloc_count_a()

// Runs after the runtime stops.
primitive Check
  fun _final() =>
    if not @finaliser_alloc_all_reaped(_Count()) then
      @pony_exitcode(2)
    elseif @finaliser_alloc_all_ran(_Count()) then
      @pony_exitcode(0)
    end

actor Main
  new create(env: Env) =>
    @pony_exitcode(1)
    for i in Range[USize].till(0, _Count()) do A.go() end
