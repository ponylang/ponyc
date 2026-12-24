use @call_get[I64](w: Wrapper val)
use @call_get_viewed[I64](w: Wrapper val)
use @call_get_viewed_twice[I64](w: Wrapper val)
use @call_first[I64](p: Pair[I64, U8] box)

class val Wrapper
  let _x: I64

  new val create(x: I64) =>
    _x = x

  fun val get(): I64 =>
    _x

class Pair[A: Any val, B: Any val]
  let _a: A
  let _b: B

  new create(a: A, b: B) =>
    _a = a
    _b = b

  fun first(): A => _a

type \c_api\ Wrapped is Wrapper

type Shared is Wrapper ref
type \c_api\ Viewed is val->Wrapper ref
type \c_api\ ViewedTwice is box->val->Shared
type \c_api\ ViewedPair is box->Pair[I64, U8] ref

actor Main
  new create(env: Env) =>
    let w: Wrapper val = Wrapper(42)
    let p = Pair[I64, U8](43, 1)

    env.exitcode(
      if @call_get(w) != 42 then
        1
      elseif @call_get_viewed(w) != 42 then
        2
      elseif @call_get_viewed_twice(w) != 42 then
        3
      elseif @call_first(p) != 43 then
        4
      else
        0
      end)
