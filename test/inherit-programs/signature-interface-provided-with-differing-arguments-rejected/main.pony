// C provides the interface T as T[U8] through S1 and T[String] through S2,
// and takes T's label() under both without defining it. Expects the error.
interface T[A: Any val]
  fun label(): String => "t"

interface S1 is T[U8]
interface S2 is T[String]

class C is (S1 & S2)
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.label())
