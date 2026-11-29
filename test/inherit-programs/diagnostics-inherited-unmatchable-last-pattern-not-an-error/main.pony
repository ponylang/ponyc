// Interface Foo's f() matches mk() as U8 then None. It is checked once, in
// Foo, where mk() can return None. C's mk() returns only U8, so for C the None
// case never matches. Expects the program to compile and print 7.
interface Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    match mk()
    | let u: U8 => u.string()
    | None => "none"
    end
class C is Foo
  new create() => None
  fun mk(): U8 => 7
actor Main
  new create(env: Env) => env.out.print(C.f())
