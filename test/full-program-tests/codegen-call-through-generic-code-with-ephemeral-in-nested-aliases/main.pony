// The ^ that E2 has and A2 doesn't is inside three type aliases. Hold[E2] and
// Hold[A2] share their code. The call of name in Hold has to find the method of
// a V, which provides only T[E2].

class X

type A0 is (X iso, None)
type E0 is (X iso^, None)
type A1 is (A0, None)
type E1 is (E0, None)
type A2 is (A1, None)
type E2 is (E1, None)

trait T[A]
  fun name(): String

class V is T[E2]
  fun name(): String => "V"

class R is T[A2]
  fun name(): String => "R"

trait Get
  fun ref get(): String

class Hold[A] is Get
  let t: T[A] ref
  new create(t': T[A] ref) => t = t'
  fun ref get(): String => t.name()

actor Main
  new create(env: Env) =>
    let holds: Array[Get] = holds.create()
    holds.push(Hold[E2](V))
    holds.push(Hold[A2](R))
    for hold in holds.values() do
      env.out.print(hold.get())
    end
