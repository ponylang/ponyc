use @pony_exitcode[None](code: I32)

// Matches of types with a recursive type alias in a type argument. The alias
// can hold a type parameter, and so can the type on the other side.
type J is (None | Array[J])
type Q[X] is (X | Array[Q[X]] ref)
type Left[X] is (Box[X] ref | Cons[Right[X]] ref)
type Right[X] is (Box[X] ref | Cons[Left[X]] ref)

trait T[A]
class C
class Box[A]
class Cons[A]
class K[A] is T[Q[A]]

actor Main
  new create(env: Env) =>
    let checks =
      [ as Bool:
        union(Box[J]) == 1
        union(Box[U8]) == 2
        generic[J](Box[J])
        not generic[U8](Box[U8])
        param_in_pattern[None](Box[(None | U8)])
        not param_in_pattern[None](Box[J])
        provided[C val](K[C val])
        not provided[U8](K[U8])
        alias_chain[U8](Cons[Left[U8]])
        not alias_chain[U16](Cons[Left[U16]])
      ]

    for (i, ok) in checks.pairs() do
      if not ok then
        @pony_exitcode(I32.from[USize](i + 1))
        return
      end
    end

  fun union(b: (Box[U8] | Box[J])): U8 =>
    match b
    | let x: Box[J] => 1
    | let x: Box[U8] => 2
    end

  fun generic[X](b: Box[X]): Bool =>
    match b
    | let x: Box[J] => true
    else
      false
    end

  fun param_in_pattern[A](b: (Box[J] | Box[(None | U8)])): Bool =>
    match b
    | let x: Box[(A | U8)] => true
    else
      false
    end

  fun provided[A](k: (K[A] | None)): Bool =>
    match k
    | let x: T[Q[C val]] => true
    else
      false
    end

  fun alias_chain[X: Any val](a: Cons[Left[X]]): Bool =>
    match a
    | let x: Cons[Left[U8]] => true
    else
      false
    end
