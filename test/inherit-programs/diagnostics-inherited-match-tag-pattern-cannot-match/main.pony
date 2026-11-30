// f() is checked once, in T, where get() returns Any tag. C's get() returns a
// String, so for C the Main tag case never matches. Expects no error, and o.
trait T
  fun get(): Any tag
  fun f(): String =>
    match get()
    | let s: Main tag => "main"
    else "o" end
class C is T
  new create() => None
  fun get(): (String val | String ref) => String
actor Main
  new create(env: Env) => env.out.print(C.f())
