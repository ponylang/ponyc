// T's _final has a ref receiver, which a _final can't have. C1 and C2 get
// T's _final, but its signature is T's, so the error is reported once, at T.
// Expects one error.
trait T
  fun ref _final() => None
class C1 is T
  new create() => None
class C2 is T
  new create() => None
actor Main
  new create(env: Env) => None
