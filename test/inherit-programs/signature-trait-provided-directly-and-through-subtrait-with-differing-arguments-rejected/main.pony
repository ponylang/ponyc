// C1 provides T[U8] directly and T[String] through S2, and takes T's label()
// under both without defining it. Expects the error.
primitive Name
  fun apply[X](): String =>
    iftype X <: U8 then "u8" else "other" end

trait T[A: Any val]
  fun label(): String => Name[A]()

trait S2 is T[String]

class C1 is (T[U8] & S2)
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C1.label())
