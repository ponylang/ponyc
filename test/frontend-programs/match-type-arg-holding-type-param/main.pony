// A type parameter can be bound to a type that holds itself, such as a
// recursive alias or a recursive interface, so a pattern whose type argument
// holds the type parameter can match it.
type Tree is (None | List[Tree])
type Tree2 is List[(None | Tree2)]

class List[T]

interface WrapI[X]
  fun f(): X

interface LoopI
  fun f(): LoopI

class Box[T]

primitive P
  fun tree[A](b: Box[A]): String =>
    match b
    | let x: Box[(None | List[A])] => "tree"
    else "else"
    end

  fun tree2[A](b: Box[A]): String =>
    match b
    | let x: Box[List[(None | A)]] => "tree2"
    else "else"
    end

  fun iface[A](b: Box[A]): String =>
    match b
    | let x: Box[WrapI[A]] => "iface"
    else "else"
    end

  fun arrow[A: String #read, B: String #read](b: Box[A]): String =>
    match b
    | let x: Box[A->String box] => "origin"
    | let y: Box[B->A] => "rhs"
    else "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.tree[Tree](Box[Tree]))
    env.out.print(P.tree2[Tree2](Box[Tree2]))
    env.out.print(P.iface[LoopI](Box[LoopI]))
    env.out.print(P.arrow[String val, String val](Box[String val]))
