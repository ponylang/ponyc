// T.mk returns an object literal of (Through & T). Sig declares get with the
// nomutate annotation, and T, with the same annotation, supplies get's body.
// The literal gets that body from both of its traits. The program must compile
// and print 3.
trait Sig
  fun \nomutate\ get(): U64

trait Through is T

trait T is Sig
  fun \nomutate\ get(): U64 => U64(1) + 2
  fun mk(): T val => object is (Through & T) end

class C is T
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.mk().get().string())
