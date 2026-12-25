// Hold[P] and Hold[E] share their code. Rec refers to itself, so the compiler
// can't check every form of the types with and without a ^. It can't decide
// whether a V can be the T in Hold, and that is an error.
class X

type Rec[A] is (A | Array[Rec[A]])
type P is Rec[X iso]
type E is Rec[X iso^]

trait T[A]
  fun name(): String

class V is T[E]
  fun name(): String => "V"

class R is T[P]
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
    holds.push(Hold[E](V))
    holds.push(Hold[P](R))
    for hold in holds.values() do
      env.out.print(hold.get())
    end
