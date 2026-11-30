trait T
  fun label(): U8 => 7

class C is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.label().string())
