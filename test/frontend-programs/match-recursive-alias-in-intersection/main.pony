// J is a union, so it can't be in an intersection. The match must not make the
// compiler unfold J without end.
type J is (None | Array[J])
interface Empty
class Box[T]

actor Main
  new create(env: Env) =>
    None

  fun apply[X](b: Box[X]) =>
    match b
    | let x: Box[(J & Empty)] => None
    end
