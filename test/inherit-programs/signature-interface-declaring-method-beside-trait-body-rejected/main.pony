// The interface S provides T as T[U8] and T[U16] but declares m() itself, so
// it takes no body from T. C takes T's m() only as T[U8], but S's declaration
// without a body conflicts with it. Expects the error.
trait T[A: Any val]
  fun m(): String => "t"

interface S is (T[U8] & T[U16])
  fun m(): String

class C is (S & T[U8])
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.m())
