// The eq that a pattern of type T is checked with takes a T. The eq of the type
// argument takes more. A match must not give it a value that only the second
// one takes, because nothing has checked the capabilities of that value: here,
// a C val would become a C ref.
trait val TakesSame[T]
  fun eq(that: T): Bool

class C
  let s: String ref = String

primitive K is TakesSame[K]
  fun eq(that: (K | C ref)): Bool =>
    match that
    | let c: C ref => c.s.append("changed"); true
    else
      true
    end

class val V is TakesSame[V]
  let n: U8
  new val create(n': U8) => n = n'
  fun eq(that: (V | C ref)): Bool =>
    match that
    | let c: C ref => c.s.append("changed"); true
    | let v: V => v.n == n
    end

// The checked eq takes a U8, and this one takes it in a union.
trait val TakesU8
  fun eq(that: U8): Bool
primitive Five is TakesU8
  fun eq(that: (U8 | C ref)): Bool =>
    match that
    | let c: C ref => c.s.append("changed"); true
    | let n: U8 => n == 5
    end

// Only one of these says that eq returns a Bool. The other's result can be a
// boxed value for its T.
interface val ReturnsBool
  fun eq(that: U16): Bool
interface val ReturnsT[T: Any val]
  fun eq(that: U16): T
primitive Six
  fun eq(that: U16): Bool => that == 6
class val Seven
  fun eq(that: (U16 | None), other: U16 = 7): Bool =>
    match that | let n: U16 => n == other else false end

primitive P
  fun alone[T: TakesSame[T] val](x: (T | C val), t: T): String =>
    match x
    | t => "eq"
    else
      "else"
    end

  fun in_tuple[T: TakesSame[T] val](x: ((T | C val), U8), t: T): String =>
    match x
    | (t, 1) => "eq"
    else
      "else"
    end

  fun behind_any[T: TakesSame[T] val](x: Any val, t: T): String =>
    match x
    | (t, U8(1)) => "eq"
    else
      "else"
    end

  fun number[T: TakesU8 val](x: (U8 | C val), t: T): String =>
    match x
    | t => "eq"
    else
      "else"
    end

  fun one_bool[T: Any val](x: U16, p: (ReturnsBool & ReturnsT[T])): String =>
    match x
    | p => "eq"
    else
      "else"
    end

  fun one_bool_in_union[T: Any val](x: U16,
    p: (Six | (ReturnsT[T] & ReturnsBool)))
    : String
  =>
    match x
    | p => "eq"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    let c: C val = recover C end
    env.out.print(P.alone[K](c, K))
    env.out.print(P.alone[K](K, K))
    env.out.print(P.alone[V](c, V(1)))
    env.out.print(P.alone[V](V(1), V(1)))
    env.out.print(P.alone[V](V(2), V(1)))
    env.out.print(P.in_tuple[K]((c, 1), K))
    env.out.print(P.in_tuple[K]((K, 1), K))
    env.out.print(P.in_tuple[K]((K, 2), K))
    env.out.print(P.behind_any[V]((c, U8(1)), V(1)))
    env.out.print(P.behind_any[V]((V(1), U8(1)), V(1)))
    env.out.print(P.number[Five](c, Five))
    env.out.print(P.number[Five](5, Five))
    env.out.print(P.number[Five](6, Five))
    env.out.print("c.s: \"" + c.s + "\"")
    env.out.print(P.one_bool[Bool](6, Six))
    env.out.print(P.one_bool[Bool](7, Six))
    env.out.print(P.one_bool[Bool](6, Seven))
    env.out.print(P.one_bool[Bool](7, Seven))
    env.out.print(P.one_bool[Any val](6, Six))
    env.out.print(P.one_bool[Any val](7, Six))
    env.out.print(P.one_bool[Any val](6, Seven))
    env.out.print(P.one_bool[Any val](7, Seven))
    env.out.print(P.one_bool_in_union[Bool](6, Six))
    env.out.print(P.one_bool_in_union[Bool](7, Six))
    env.out.print(P.one_bool_in_union[Bool](6, Seven))
    env.out.print(P.one_bool_in_union[Bool](7, Seven))
    env.out.print(P.one_bool_in_union[Any val](6, Six))
    env.out.print(P.one_bool_in_union[Any val](7, Six))
    env.out.print(P.one_bool_in_union[Any val](6, Seven))
    env.out.print(P.one_bool_in_union[Any val](7, Seven))
