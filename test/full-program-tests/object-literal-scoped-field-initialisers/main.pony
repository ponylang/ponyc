// An object literal's field initialiser that is its own scope, such as an if
// or a match, keeps its value.
primitive P
  fun apply(y: U8, c: Bool): (U8, Bool) =>
    let o =
      object
        let f: U8 = match y | 1 => 2 else 3 end
        let b: Bool = if c then false else true end
      end
    (o.f, o.b)

actor Main
  new create(env: Env) =>
    (let f, let b) = P(1, true)
    env.out.print(f.string() + " " + b.string())
