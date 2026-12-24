// The compiler can't compare these type arguments with themselves by their
// structure. For a union pattern or a trait pattern, the match looks in the
// value's descriptor. The result must be the same as that of the compiler's
// check of the types.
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
class Z
class Named
  let name: String = "a name"

class W[T]
  fun exhaustive(x: (G[Array[Array[T]]] box | Z box | Named box)): String =>
    match \exhaustive\ x
    | let g: (G[Array[Array[T]]] box | Z box) => "G or Z"
    | let n: Named box => n.name
    end

  fun with_else(x: (G[Array[Array[T]]] box | Z box | None)): String =>
    match x
    | let g: (G[Array[Array[T]]] box | Z box) => "G or Z"
    else
      "else"
    end

  fun any(x: Any box): String =>
    match x
    | let g: (G[Array[Array[T]]] box | Z box) => "G or Z"
    else
      "else"
    end

  fun with_as(x: (G[Array[Array[T]]] box | Z box | None)): String =>
    try
      x as (G[Array[Array[T]]] box | Z box)
      "as"
    else
      "as error"
    end

  fun tuple(x: ((G[Array[Array[T]]] box | Z box | Named box), U8)): String =>
    match \exhaustive\ x
    | (let g: (G[Array[Array[T]]] box | Z box), _) => "tuple G or Z"
    | (let n: Named box, _) => n.name
    end

  fun of_trait(x: (Tr[Array[Array[T]]] box | Named box)): String =>
    match \exhaustive\ x
    | let t: Tr[Array[Array[T]]] box => "Tr"
    | let n: Named box => n.name
    end

  // The first case takes every G, so no value reaches the second one.
  fun dead[A, B](x: (A | B)): String =>
    match x
    | let g: G[Array[Array[T]]] box => "box"
    | let g: G[Array[Array[T]]] val => "val"
    else
      "else"
    end

  fun run(env: Env) =>
    env.out.print(exhaustive(G[Array[Array[T]]]))
    env.out.print(exhaustive(Named))
    env.out.print(with_else(G[Array[Array[T]]]))
    env.out.print(with_else(None))
    env.out.print(any(G[Array[Array[T]]]))
    env.out.print(with_as(G[Array[Array[T]]]))
    env.out.print(tuple((G[Array[Array[T]]], 1)))
    env.out.print(of_trait(K[Array[Array[T]]]))
    env.out.print(of_trait(Named))
    env.out.print(dead[Any val, Any ref](recover val G[Array[Array[T]]] end))

actor Main
  new create(env: Env) =>
    W[U8].run(env)
    W[E0].run(env)
