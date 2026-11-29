// C is provided T twice, as T[U8] through S1 and T[String] through S2, and
// takes T's label() under both: an error once bodies are attached. Main
// also has a type error, and bodies are attached only when the expr pass
// reports no errors. Expects only the type error.
primitive Name
  fun apply[X](): String =>
    iftype X <: U8 then "u8" else "other" end

trait T[A: Any val]
  fun label(): String => Name[A]()

trait S1 is T[U8]
trait S2 is T[String]

class C is (S1 & S2)
  new create() => None

actor Main
  new create(env: Env) =>
    let n: U8 = "not a number"
    env.out.print(C.label())
