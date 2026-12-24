// The compiler can't compare these type arguments with themselves by their
// structure. Each pattern's type is also written in its match type.
class N0
class N1
class N2
class N3
class N4
class N5
class N6
class N7
type E0 is (N0 | N1 | Array[E0] | Array[E1])
type E1 is (N2 | N3 | Array[E1] | Array[E2])
type E2 is (N4 | N5 | Array[E2] | Array[E3])
type E3 is (N6 | N7 | Array[E3] | Array[E0])
class G[T]
trait Tr[T]
class K[T] is Tr[T]

class W[T]
  fun f(x: (G[Array[Array[T]]] box | None)): String =>
    match x
    | let g: G[Array[Array[T]]] box => "G"
    | None => "None"
    end

  fun make(): String => f(G[Array[Array[T]]])

  fun trait_f(x: (Tr[T] box | None)): String =>
    match x
    | let t: Tr[T] box => "Tr"
    | None => "None"
    end

  fun make_trait(): String => trait_f(K[T])

  fun tuple_f(x: ((G[Array[Array[T]]] box | None), Bool)): String =>
    match x
    | (let g: G[Array[Array[T]]] box, true) => "G true"
    | (_, true) => "true"
    | (_, false) => "false"
    end

  fun make_tuple(): String => tuple_f((G[Array[Array[T]]], true))

actor Main
  new create(env: Env) =>
    let w = W[E0]
    env.out.print(w.f(None))
    env.out.print(w.make())
    env.out.print(w.trait_f(None))
    env.out.print(w.make_trait())
    env.out.print(w.tuple_f((None, true)))
    env.out.print(w.make_tuple())
