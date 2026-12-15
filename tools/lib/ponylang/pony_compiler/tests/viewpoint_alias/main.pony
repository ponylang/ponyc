// The session tests compile this to a pass before expr. `this->Alias`, a
// viewpoint over a type alias, is a type the compiler checks only at the expr
// pass, so `get` must keep that return type.
type Alias is String

class C
  let s: Alias = ""

  fun get(): this->Alias => s

actor Main
  new create(env: Env) =>
    None
