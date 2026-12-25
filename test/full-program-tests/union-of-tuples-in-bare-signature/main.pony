// A bare lambda, a function pointer from C and a method that C calls, each with
// a union of tuples in its signature that is stored in place. A function in C
// takes a struct like pair_t in another way on Windows, so that part doesn't
// run there.

use @callit[U32](f: @{((U32, (U8 | None))): U32}) if not windows
use @getf[@{((U32, (U8 | None))): U32}]() if not windows
use @call_get[U8](f: Pointer[None] tag, receiver: Any tag) if not windows

type Q[A] is (A | (U32, None))
type V is (U32, (U8 | None))

primitive H[A: Any val]
  fun @on(n: Q[A]): U32 =>
    match n
    | (let x: U32, _) => x
    else 99
    end

  fun call(g: @{(Q[A]): U32}, a: A): U32 => g(a)

class val T

type TT is (T, U8)

class C[X: Any val]
  let t: X
  new create(t': X) => t = t'
  fun box get(): this->X => t

// The function pointer has the result type A->X, which becomes (TT | TT).
primitive Viewpoint
  fun get[X: Any val, A: (C[X] ref | C[X] val)](a: A): U8 =>
    ifdef windows then
      11
    else
      @call_get(addressof a.get, a)
    end

actor Main
  new create(env: Env) =>
    let parameter: @{(Q[V]): U32} = @{(n: V): U32 => n._1}
    env.out.print(parameter((5, None)).string())

    let result: @{(): Q[V]} = @{(): V => (6, None)}
    match result()
    | (let x: U32, _) => env.out.print(x.string())
    end

    let as_union: @{(Q[V]): U32} = @{(n: Q[V]): U32 => 7}
    let as_tuple: @{(V): U32} = @{(n: V): U32 => n._1}
    env.out.print(as_union((8, None)).string() + " "
      + as_tuple((8, None)).string())

    ifdef windows then
      env.out.print("9")
      env.out.print("10")
    else
      env.out.print(@callit(addressof H[V].on).string())
      env.out.print(H[V].call(@getf(), (10, None)).string())
    end

    let c: (C[TT] ref | C[TT] val) = C[TT]((T, 11))
    env.out.print(Viewpoint.get[TT, (C[TT] ref | C[TT] val)](c).string())
