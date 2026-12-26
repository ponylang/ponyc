interface val L
  fun u8(): U8
interface val K
  fun u16(): U16
interface Y[Z: Any val]
  fun f[T: Any val](t: T): (Z | Stringable val) ?
interface M2
  fun f[T: Any val](t: T): (Stringable val & L)
interface M1
  fun f[T: Any val](t: T): Stringable val ?
class C
  fun f[T: Any val](t: T): U32 => 42
class D
  fun f[T: Any val](t: T): U32 => 43
primitive G[Z: Any val]
  fun call(x: (M1 & Y[Z] & M2)): String =>
    x.f[U8](1).string()
actor Main
  new create(env: Env) =>
    env.out.print(G[(Stringable val & K)].call(C))
    env.out.print(G[(Stringable val & K)].call(D))
