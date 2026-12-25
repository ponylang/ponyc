// Hold[P] and Hold[E] share their code. The call of name in Hold needs to run
// the method of the object. Eight iso types in one type argument are the most
// for which the compiler checks every form with and without a ^ (TYPE_FORMS_MAX
// in typeforms.h).
class X

type P is (X iso, X iso, X iso, X iso, X iso, X iso, X iso, X iso)
type E is (X iso^, X iso, X iso, X iso, X iso, X iso, X iso, X iso)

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
