// B is a Stringable, for a call and for a match.
class B
  new create() => None
  fun string(excited: Bool = false): String iso^ => "B".clone()

actor Main
  new create(env: Env) =>
    let s: Stringable box = B
    env.out.print(s.string())
    let a: Any box = B
    match a
    | let x: Stringable box => env.out.print("Stringable " + x.string())
    else
      env.out.print("no")
    end
