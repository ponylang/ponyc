// The intersection's members have a type argument with an iso. A release build
// rejects a \noalloc\ method that can allocate, and it must not reject this
// one, whose call can only reach methods that don't allocate.

type Bytes is Array[U8] val

class X

trait ResultT[Z]
  fun \noalloc\ @m(a: (U32, String)): U64

interface ResultI
  fun @m(a: (U32, Bytes)): (U64 | None)

class Result1[Z] is ResultT[Z]
  new create() => None

  fun \noalloc\ @m(a: (U32, (String | Bytes))): U64 => a._1.u64()

class Result2[Z] is ResultT[Z]
  new create() => None

  fun \noalloc\ @m(a: (U32, (String | Bytes))): U64 => a._1.u64() + 1

primitive Results
  fun \noalloc\ noalloc(x: (ResultT[X iso] & ResultI), y: Bytes): U64 =>
    generic[(ResultT[X iso] & ResultI)](x, y)

  fun generic[Y: ResultI ref](x: Y, y: Bytes): U64 =>
    match x.m((1, y))
    | let n: U64 => n
    else
      0
    end

actor Main
  new create(env: Env) =>
    let y: Bytes = recover Array[U8] end
    env.out.print(Results.noalloc(Result1[X iso], y).string())
    env.out.print(Results.noalloc(Result2[X iso], y).string())
