// Sig in sig.pony declares get with no body. Donor in donor.pony provides Sig
// and gives get its body, so the debug info of C.get should name donor.pony,
// line 9 for the method and lines 10-11 for the body. The test checks only that
// the program prints 42.
class C is Donor
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.get().string())
