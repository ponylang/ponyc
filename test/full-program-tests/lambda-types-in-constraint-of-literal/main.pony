// Methods of literals whose type parameter has a constraint with more than one
// lambda type that names the type parameter.

actor Main
  new create(env: Env) =>
    let o = object
      fun either[
        A: ({(U8): U8} val | {(U8, U8): U16} val | {(A): U8} val
          | {(A, A): U16} val)](
        a: A)
        : U16
      =>
        match a
        | let f: {(U8): U8} val => f(3).u16()
        | let g: {(U8, U8): U16} val => g(3, 4)
        else
          0
        end
    end

    env.out.print(o.either[{(U8): U8} val]({(x) => x + 1}).string())
    env.out.print(
      o.either[{(U8, U8): U16} val]({(x, y) => (x * y).u16()}).string())

    let l =
      {[A: ({(A): U8} val | {(U8, U8): U16} val | {(A, A): U16} val)](a: A): U16
      =>
        match a
        | let g: {(U8, U8): U16} val => g(5, 6)
        else
          0
        end}

    env.out.print(
      l[{(U8, U8): U16} val]({(x, y) => (x * y).u16()}).string())
