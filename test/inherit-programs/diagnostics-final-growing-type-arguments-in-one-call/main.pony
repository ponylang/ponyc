// Whether walk sends depends on its type arguments, and they grow with every
// call. So ponyc can't say that it doesn't send. Expects the _final error with
// a note at the call of walk.
actor Act

class Node[A, B]

class Tree[A]
  new create() => None

  fun walk(n: Bool) =>
    iftype A <: Act then Act end
    if n then
      Tree[Node[A, None]].walk(n)
      Tree[Node[None, A]].walk(n)
    end

primitive H
  fun quiet() => None

class C
  new create() => None
  fun _final() =>
    Tree[None].walk(true)
    H.quiet()

actor Main
  new create(env: Env) => None
