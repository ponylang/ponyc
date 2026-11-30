// C1 and C2 are each provided T twice, as T[U8] through S1 and T[String]
// through S2, in opposite orders. Each takes T's label() under two sets of
// type arguments without defining it. Expects the same error for each.
primitive Name
  fun apply[X](): String =>
    iftype X <: U8 then "u8" else "other" end

trait T[A: Any val]
  fun label(): String => Name[A]()

trait S1 is T[U8]
trait S2 is T[String]

class C1 is (S1 & S2)
  new create() => None

class C2 is (S2 & S1)
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C1.label() + C2.label())
