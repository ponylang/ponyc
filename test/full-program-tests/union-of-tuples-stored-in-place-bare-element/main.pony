// A bare lambda is a raw function pointer, and a Pointer[None] is a raw pointer
// too. Neither can be in a union, so the element of the tuple that the union is
// stored as has one of the types, and tracing and `is` must not read a
// descriptor from it.

use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_alloc[Pointer[None] tag](ctx: Pointer[None], size: USize)
use @memcpy[Pointer[None]](
  a: Pointer[None] tag,
  b: Pointer[None] tag,
  n: USize)

interface val I1
  fun f(a: U8): U8

interface val I2
  fun f(b: U8): U8

class C
  let n: U32
  new create(n': U32) => n = n'

type B1 is @{(I1): U8}
type B2 is @{(I2): U8}
type P is ((B1, C ref) | (Pointer[None] tag, C val))
type B is ((B1, C ref) | (B2, C val))

actor Main
  let ps: Array[P] = ps.create()
  // The garbage collector doesn't follow a number, so only `ps` keeps the
  // memory at these addresses.
  let addresses: Array[USize] = addresses.create()
  let o: OutStream

  new create(env: Env) =>
    o = env.out
    let b1: B1 = @{(i: I1): U8 => i.f(3)}
    let c = C(1)
    o.print("same " + same((b1, c), (b1, c)).string())
    o.print("same " + same_or_pointer((b1, c), (b1, c)).string())
    o.print("same " + same((b1, c), (b1, C(1))).string())

    var i: U64 = 0
    while i < 200 do
      let p = @pony_alloc(@pony_ctx(), 64)
      var v: U64 = 1000 + i
      @memcpy(p, addressof v, 8)
      ps.push((p, recover val C(i.u32()) end))
      addresses.push(p.usize())
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    again(0)
  fun same(a: B, b: B): Bool => a is b
  fun same_or_pointer(a: P, b: P): Bool => a is b

  be again(k: USize) =>
    let junk = Array[Array[U64]]
    var i: USize = 0
    while i < 3000 do junk.push(Array[U64].init(7, 8)); i = i + 1 end
    @pony_triggergc(@pony_ctx())
    if k < 4 then again(k + 1) else check() end

  fun check() =>
    var bad: USize = 0
    var i: U64 = 0
    for address in addresses.values() do
      var v: U64 = 0
      @memcpy(addressof v, address, 8)
      if v != (1000 + i) then bad = bad + 1 end
      i = i + 1
    end
    o.print("bad " + bad.string())
