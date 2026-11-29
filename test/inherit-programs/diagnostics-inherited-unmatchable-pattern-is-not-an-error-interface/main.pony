// Interface Foo's f() matches mk() against None. It is checked once, in Foo,
// where mk() can return None. C's mk() returns only U8, so for C that pattern
// never matches. Expects the program to compile and print 3.
interface Foo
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
