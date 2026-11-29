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
  new create(env: Env) => env.out.print(C.label())
