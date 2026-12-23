// A `try ... then` without `else`, used as a value. Its body can raise an error,
// and with no `else`, the `try` gives `None` on an error. So its type,
// `(C | None)`, differs from the declared `(T | None)`, and no other expression
// in the program has it. Code generation needs reach to add the type of a `try`
// that has a `then` and no `else`. Expects "then" and then "C".
trait T
  fun name(): String

class C is T
  fun name(): String => "C"

actor Main
  new create(env: Env) =>
    let x: (T | None) = try _c()? then env.out.print("then") end
    match x
    | let t: T => env.out.print(t.name())
    end

  fun _c(): C ? =>
    if false then error end
    C
