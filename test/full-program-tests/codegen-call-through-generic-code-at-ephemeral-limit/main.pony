// P and E differ only in a ^ on each of eight iso types, the most that the
// compiler tries with and without the ^ (TYPE_FORMS_MAX in typeforms.h). The
// call of name in each Hold needs to run the method of the object.
class X

type P is (X iso, X iso, X iso, X iso, X iso, X iso, X iso, X iso)
type E is (X iso^, X iso, X iso, X iso, X iso, X iso, X iso, X iso)

trait T[A: #any*]
  fun name(): String

class V is T[E]
  fun name(): String => "V"

class R is T[P]
  fun name(): String => "R"

trait Get
  fun ref get(): String

class Hold[A: #any*] is Get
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
