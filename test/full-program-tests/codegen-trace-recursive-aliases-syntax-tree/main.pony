// The aliases have the shape of a syntax tree: each has an array of itself and
// one of the next. The compiler's check of whether two uses of one of them are
// the same type stops before it decides. It compares a type with itself, and
// such a pair is the same, so no trace depends on that check.
class N0
class N1
class N2
class N3
class N4
class N5
class N6
class N7
class N8
class N9
class N10
class N11

type E0 is (N0 | N1 | Array[E0] | Array[E1])
type E1 is (N2 | N3 | Array[E1] | Array[E2])
type E2 is (N4 | N5 | Array[E2] | Array[E3])
type E3 is (N6 | N7 | Array[E3] | Array[E4])
type E4 is (N8 | N9 | Array[E4] | Array[E5])
type E5 is (N10 | N11 | Array[E5] | Array[E0])

class H
  var h: ((Array[E0] ref, U8) | (Array[(E0 | None)] val, U8) | None) = None
  new create() => None

actor Main
  new create(env: Env) =>
    take(recover iso H end)
  be take(h: H iso) => None
