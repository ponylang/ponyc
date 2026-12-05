// Capability conversions on a value of a type parameter's type: each method
// compiles, and each returns the object it was given.
class A
  var n: U64 = 0
  new iso create(n': U64) => n = n'
  fun get(): U64 => n
  fun val val_get(): U64 => n

primitive Fwd
  fun go[U: A iso](u: U): A val => consume val u
  fun same[V](v: V): V^ => consume v

actor Main
  fun forward[T: A iso](x: T): A val => Fwd.go[T](consume x)
  fun pass_converted[T: A iso](x: T): A val => Fwd.same(consume val x)
  fun consume_val[T: A iso](x: T): A val => consume val x
  fun recover_val[T: A iso](x: T): A val => recover val consume x end
  fun consume_tag[T: A iso](x: T): A tag => consume tag x
  fun chain_val[T: A iso](x: T): A val => (consume val x).>val_get()

  new create(env: Env) =>
    env.out.print(consume_val[A iso](A(1)).get().string())
    env.out.print(recover_val[A iso](A(2)).get().string())
    let a3: A iso = A(3)
    let id = digestof a3
    let t = consume_tag[A iso](consume a3)
    env.out.print(if (digestof t) == id then "3" else "?" end)
    env.out.print(chain_val[A iso](A(4)).get().string())
    env.out.print(forward[A iso](A(5)).get().string())
    env.out.print(pass_converted[A iso](A(6)).get().string())
