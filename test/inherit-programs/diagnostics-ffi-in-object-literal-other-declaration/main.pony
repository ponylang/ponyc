// lib and this package declare the same C function with other return types.
// An object literal in a default method of lib's T calls it with lib's
// declaration, also on C, which is in this package. The two declarations can't
// be in one program, so the test expects an error.
use l = "lib"
use @llabs[U8](x: I64)

class C is l.T

actor Main
  new create(env: Env) =>
    env.out.print(C.f().g().string() + " " + @llabs(-7).string())
