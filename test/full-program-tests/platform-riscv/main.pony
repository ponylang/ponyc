// Platform.riscv() agrees with ifdef riscv whether the call is inlined or goes
// through the method body, which a call through an interface does.
interface _Arch
  fun riscv(): Bool

actor Main
  new create(env: Env) =>
    let a: _Arch val = Platform
    let flag = ifdef riscv then true else false end
    env.out.print(((Platform.riscv() == flag) and (a.riscv() == flag)).string())
