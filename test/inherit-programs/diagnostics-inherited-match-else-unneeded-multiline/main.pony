// f() is checked once, in Foo, where mk() can return None, so the else is
// needed. C's mk() returns U8, so for C the else never runs. Expects 7.
trait Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    match mk()
    | let u: U8 => u.string()
    else
      "none"
    end
class C is Foo
  new create() => None
  fun mk(): U8 => 7
actor Main
  new create(env: Env) => env.out.print(C.f())
