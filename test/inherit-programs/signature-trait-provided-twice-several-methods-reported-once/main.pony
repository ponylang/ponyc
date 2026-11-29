// C takes T's a and c under two sets of type arguments and defines b itself.
// Expects one error, naming a, with a note that C takes 1 more of T's
// methods this way.
trait T[A: Any val]
  fun a(): String => "a"
  fun b(): String => "b"
  fun c(): String => "c"

trait S1 is T[U8]
trait S2 is T[String]

class C is (S1 & S2)
  new create() => None
  fun b(): String => "own b"

actor Main
  new create(env: Env) => env.out.print(C.a())
