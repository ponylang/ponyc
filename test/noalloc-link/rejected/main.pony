use "other"
use @getpid[I32]() if not windows
use @_getpid[I32]() if windows

class Foo
  let n: U64

  new create(n': U64) =>
    n = n'

class Pair
  let a: U64
  let b: U64

  new create(a': U64, b': U64) =>
    a = a'
    b = b'

  fun sum(): U64 =>
    a + b

struct Shared
  embed first: Foo = Foo(1)
  let m: U64

  new create(m': U64) =>
    m = m'

class Holder
  let data: Array[U8]

  new \noalloc\ create(n: USize) =>
    data = Array[U8].init(1, n)

actor Main
  new create(env: Env) =>
    let n = env.args.size() + 2
    env.out.print(_make(n).size().string())
    env.out.print(_one(n.u64()).n.string())
    env.out.print(_escape(n.u64()).sum().string())
    env.out.print(_shared(n.u64()).m.string())
    env.out.print(Holder(n).data.size().string())
    env.out.print(_ffi().string())
    env.out.print(_other(n).size().string())
    env.out.print(_pure(n.u64()).string())

  fun \noalloc\ _make(n: USize): Array[U8] =>
    Array[U8].init(0, n)

  fun \noalloc\ _one(x: U64): Foo =>
    Foo(x)

  fun \noalloc\ _escape(x: U64): Pair =>
    Pair(x, 2)

  fun \noalloc\ _shared(x: U64): Shared =>
    Shared(x)

  fun \noalloc\ _other(n: USize): Array[U8] =>
    Other(n)

  fun \noalloc\ _ffi(): I32 =>
    _pid()

  fun _pid(): I32 =>
    ifdef windows then
      @_getpid()
    else
      @getpid()
    end

  fun \noalloc\ _pure(x: U64): U64 =>
    x + 1
