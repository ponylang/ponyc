// f() is checked once, in Foo, where mk() can return None. C's mk() returns
// U8, so for C the None case never matches. Expects no error, and 3.
trait Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    match mk()
    | None => "none"
    | let u: U8 => u.string()
    end
class C is Foo
  new create() => None
  fun mk(): U8 => 3
actor Main
  new create(env: Env) => env.out.print(C.f())
