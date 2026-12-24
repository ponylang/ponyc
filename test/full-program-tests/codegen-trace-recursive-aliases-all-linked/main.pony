// Each alias has an array of every alias. A comparison of two of them that
// takes each pair of members again doesn't end in a reasonable time.
class C0
class C1
class C2
class C3

type E0 is (Array[E0] | Array[E1] | Array[E2] | Array[E3] | C0)
type E1 is (Array[E0] | Array[E1] | Array[E2] | Array[E3] | C1)
type E2 is (Array[E0] | Array[E1] | Array[E2] | Array[E3] | C2)
type E3 is (Array[E0] | Array[E1] | Array[E2] | Array[E3] | C3)

class H
  var h: ((Array[E0] ref, U8) | (Array[E1] val, U8) | None) = None
  new create() => None

actor Main
  new create(env: Env) =>
    take(recover iso H end)
  be take(h: H iso) => None
