// The program uses Hold[X iso^] and Hold[X iso], and the compiler finds
// Hold[X iso] first. A V is a T[X iso^, X iso], with a ^ in one place and not
// in the other. The call of name in Hold[X iso^] has to find the method of a V.

class X

trait T[A: #any*, B]
  fun name(): String

class V is T[X iso^, X iso]
  fun name(): String => "V"

class R is T[X iso, X iso]
  fun name(): String => "R"

trait Get
  fun ref get(): String

class Hold[A: #any*] is Get
  let t: T[A, X iso] ref
  new create(t': T[A, X iso] ref) => t = t'
  fun ref get(): String => t.name()

actor Main
  new create(env: Env) =>
    let holds: Array[Get] = holds.create()
    holds.push(Hold[X iso^](V))
    holds.push(Hold[X iso](R))

    for hold in holds.values() do
      env.out.print(hold.get())
    end
