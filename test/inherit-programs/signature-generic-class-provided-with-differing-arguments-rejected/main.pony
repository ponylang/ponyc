// C[X] provides T as T[X] and T[U8], and takes T's label() under both without
// defining it. That holds whatever X is, so C is rejected even though C[U8]
// is the only use. Expects the error.
trait T[A: Any val]
  fun label(): String => "t"

class C[X: Any val] is (T[X] & T[U8])
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C[U8].label())
