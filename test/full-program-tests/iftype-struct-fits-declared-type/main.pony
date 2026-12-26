// Outside the iftype, a Holder[A] has no type, because A can be a U32. Each
// branch still fits the declared type that the value goes to.
struct Holder[X: (U8 | U16)]
  var value: U32
  new create(value': U32) => value = value'

class Named[X: (U8 | U16)]
  let name: String
  new create(name': String) => name = name'

primitive P[A: (U8 | U16 | U32)]
  fun holder[B: (U8 | U16)](): Holder[B] => Holder[B](1)
  fun named[B: (U8 | U16)](): Named[B] => Named[B]("then")

  fun from_let(): U32 =>
    let h: Holder[U8] = iftype A <: U8 then holder[A]() else Holder[U8](2) end
    h.value

  fun from_result(): Holder[U8] =>
    iftype A <: U8 then holder[A]() else Holder[U8](2) end

  fun from_argument(): U32 =>
    value_of(iftype A <: U8 then holder[A]() else Holder[U8](2) end)

  fun value_of(h: Holder[U8]): U32 => h.value

  fun from_class(): String =>
    let n: (Named[U8] | None) = iftype A <: U8 then named[A]() end
    match n
    | let n': Named[U8] => n'.name
    | None => "none"
    end

  fun from_tuple(): U32 =>
    (let h: Holder[U8], _) =
      iftype A <: U8 then (holder[A](), 3) else (Holder[U8](2), U8(4)) end
    h.value

  fun apply(env: Env) =>
    env.out.print(from_let().string() + " " + from_result().value.string() +
      " " + from_argument().string() + " " + from_class() + " " +
      from_tuple().string())

actor Main
  new create(env: Env) =>
    P[U8](env)
    P[U16](env)
    P[U32](env)
