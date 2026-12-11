// With U8 for both B and C, the getter's (this->B | this->C) is a union of U8
// with itself, which must be the plain U8. The program must compile and print
// field.
class Holder[B: Any val, C: Any val]
  let _x: (B | C)
  new create(b: B) => _x = b
  fun get(): (this->B | this->C) => _x
  fun name(): String =>
    match get()
    | let y: B => "field"
    else "other" end

actor Main
  new create(env: Env) =>
    env.out.print(Holder[U8, U8](1).name())
