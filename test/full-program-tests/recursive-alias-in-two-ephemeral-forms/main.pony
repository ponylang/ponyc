// The type arguments of the two types name an alias that has one of the types
// in it. The compiler has to stop when it looks through them.
class Node[A, B]
  new create() => None

type Rec is (None | Node[Rec, String iso])

actor Main
  new create(env: Env) =>
    let a = Node[Rec, String iso]
    let b = Node[Rec, String iso^]
    env.out.print("ok")
