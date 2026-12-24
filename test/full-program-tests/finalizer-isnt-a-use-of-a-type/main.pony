// The compiler can't decide whether a Grow[U8] is a Loop. The program never has
// a Grow[U8], so that doesn't matter. Its _final doesn't change that, because
// nothing makes an object for it to finalize.

class Wrap[A]

class Grow[A]
  fun next(): Grow[Wrap[A]] => Grow[Wrap[A]]
  fun _final() => None

interface Loop
  fun next(): Loop

class Ring
  fun next(): Loop => Ring

actor Main
  new create(env: Env) =>
    let unused = Array[Grow[U8]]
    let l: Loop = Ring
    l.next()
    env.out.print(unused.size().string())
