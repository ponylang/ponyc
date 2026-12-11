// A field typed `Id[T] val`, with `T: A #read`, is `val` whatever the type
// argument is. Reading it in a `box` method gives an `A val` for each one.
type Id[X] is X

class A
  var n: U64 = 7

class C[T: A #read]
  var f: Id[T] val
  new create(f': Id[T] val) => f = f'
  fun box get(): A val => f

actor Main
  new create(env: Env) =>
    let a: A val = recover val A end
    env.out.print(C[A ref](a).get().n.string())
    env.out.print(C[A box](a).get().n.string())
    env.out.print(C[A val](a).get().n.string())
