// The compiler can't compare these type arguments with themselves by their
// structure. A type that provides a trait or an interface with them matches it.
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
class val A
class val Box[T: Any val]
type Six is
  (A | Box[(A | Box[(A | Box[(A | Box[(A | Box[(A | Box[Six])])])])])])

class X
trait Tr[T]
class K[T] is Tr[T]
interface Gives[T]
  fun give(): (T | None)
class Giver[T] is Gives[T]
  fun give(): (T | None) => None
trait Pair[T, U]
class KPair[T, U] is Pair[T, U]

class W[T]
  fun class_as_trait(x: (K[Array[Array[T]]] box | None)): String =>
    match x
    | let t: Tr[Array[Array[T]]] box => "K as Tr"
    else
      "else"
    end

  fun trait_as_class(x: (Tr[Array[Array[T]]] box | None)): String =>
    match x
    | let k: K[Array[Array[T]]] box => "Tr as K"
    else
      "else"
    end

  fun interface_as_itself(x: (Gives[Array[Array[T]]] box | None)): String =>
    match x
    | let g: Gives[Array[Array[T]]] box => "Gives"
    else
      "else"
    end

  fun class_as_interface(x: (Giver[Array[Array[T]]] box | None)): String =>
    match x
    | let g: Gives[Array[Array[T]]] box => "Giver as Gives"
    else
      "else"
    end

  // With a ^ in a type argument.
  fun eph_trait(x: (Pair[X iso^, Array[Array[T]]] box | None)): String =>
    match x
    | let p: Pair[X iso^, Array[Array[T]]] box => "Pair"
    | None => "None"
    end

  fun eph_class(x: (KPair[X iso^, Array[Array[T]]] box | None)): String =>
    match x
    | let p: KPair[X iso^, Array[Array[T]]] box => "KPair"
    else
      "else"
    end

  fun eph_class_as_trait(x: (KPair[X iso^, Array[Array[T]]] box | None))
    : String
  =>
    match x
    | let p: Pair[X iso^, Array[Array[T]]] box => "KPair as Pair"
    else
      "else"
    end

  fun run(env: Env) =>
    env.out.print(class_as_trait(K[Array[Array[T]]]))
    env.out.print(trait_as_class(K[Array[Array[T]]]))
    env.out.print(interface_as_itself(Giver[Array[Array[T]]]))
    env.out.print(class_as_interface(Giver[Array[Array[T]]]))
    env.out.print(eph_trait(KPair[X iso^, Array[Array[T]]]))
    env.out.print(eph_trait(None))
    env.out.print(eph_class(KPair[X iso^, Array[Array[T]]]))
    env.out.print(eph_class_as_trait(KPair[X iso^, Array[Array[T]]]))

primitive P
  fun nested[T: Any val](x: (K[T] | None)): String =>
    match x
    | let t: Tr[T] => "K as Tr"
    | None => "None"
    end

actor Main
  new create(env: Env) =>
    W[U8].run(env)
    W[E0].run(env)
    env.out.print(P.nested[Six](K[Six]))
    env.out.print(P.nested[Six](None))
