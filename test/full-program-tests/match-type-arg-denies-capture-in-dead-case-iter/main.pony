// The standard library's Iter matches a value of its type parameter against
// None after the case that takes the value. None provides Stringable, so with
// Iter[Stringable] no value reaches the case for None, and it is left out.
use "itertools"

actor Main
  new create(env: Env) =>
    let words = ["a"; "b"; "c"]
    let it = Iter[String](words.values())
      .filter_map[Stringable]({(w) => if w != "b" then w else None end })
    for s in it do
      env.out.print(s.string())
    end

    for s in Iter[Stringable].maybe(U8(7)) do
      env.out.print(s.string())
    end
