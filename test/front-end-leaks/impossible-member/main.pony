trait _Left
  fun tag add(a: U8, b: U8): U8

trait _Right
  fun tag add(b: U8, a: U8): U8

trait _Both

type _Boxes is (_Both box | _Both ref)
type _Inner is ((_Left val | _Right ref | _Right box) & _Boxes)
type _Outer is (_Inner | _Right tag)

primitive _Impossible
  // An A can't be a _Left. To find that out, ponyc copies the types that _Inner
  // and _Outer stand for, and removes _Left from the copies.
  fun valid[A: _Outer](x: A): U8 =>
    x.add(where a = 1, b = 2)

  fun invalid[A: (_Inner | _Left tag)](x: A): U8 =>
    x.add(where a = 1, b = 2)

actor Main
  new create(env: Env) =>
    None
