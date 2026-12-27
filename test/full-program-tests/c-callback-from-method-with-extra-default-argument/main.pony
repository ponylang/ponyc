// The function pointer has the parameters of the trait's method. The class
// evaluates its default argument when C calls the function.
use "lib:c-callback-from-box-method-additional"
use @codegentest_ccallback[I32](self: T box, cb: Pointer[None], value: I32)

trait T
  fun f(a: I32): I32
  fun go(): I32 => @codegentest_ccallback(this, addressof this.f, 1)

class C is T
  new create() => None
  fun f(a: I32, b: I32 = 5): I32 => a + b

actor Main
  new create(env: Env) => env.out.print(C.go().string())
