// P and E differ only in a ^ inside a type that refers to itself. They are
// different types, so each Hold has its own get, which calls the method of the
// object that it holds.
class X
class Many[A: #any*]

type Rec[A: #any*] is (A | Many[Rec[A]])
type P is Rec[X iso]
type E is Rec[X iso^]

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
