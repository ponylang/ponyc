// The type of _y seen through `this` is a `this->A` or a None for every type
// argument. Expects the value of each one, read through a ref, a val and a box.
actor Main
  new create(env: Env) =>
    let with_a: Holder[A] = Holder[A](A(1))
    env.out.print(Show(with_a.get()))

    let with_none: Holder[None] = Holder[None](None)
    env.out.print(Show(with_none.get()))

    let shared: Holder[A] val = recover Holder[A](A(2)) end
    env.out.print(Show(shared.get()))

    let read_only: Holder[(A | None)] box = Holder[(A | None)](A(3))
    env.out.print(Show(read_only.get()))

    // The result of a ref receiver is an A ref.
    match with_a.get()
    | let a: A => a.n = 4
    end
    env.out.print(Show(with_a.get()))

class A
  var n: U8
  new create(n': U8) => n = n'

class Holder[U: (A ref | None)]
  let _y: U
  new create(y: U) => _y = y
  fun get(): this->(A | None) => _y

primitive Show
  fun apply(x: (A box | None)): String =>
    match x
    | let a: A box => a.n.string()
    | None => "none"
    end
