// The right side calls a generic method, with the type argument written and
// inferred. Each assignment is a capability error.
primitive P
  fun id[A](x: A): A => x

actor Main
  new create(env: Env) =>
    let s: String iso = P.id[String ref](String)
    let t: String iso = P.id(String)
