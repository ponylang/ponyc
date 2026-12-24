// The two types differ only in the innermost type argument, five levels down.
type A5[A: Any val] is Array[Array[Array[Array[Array[A] val] val] val] val] val

actor Main
  new create(env: Env) =>
    f(env,
      recover val Array[Array[Array[Array[Array[U16] val] val] val] val] end)

  fun f(env: Env, x: (A5[U8] | A5[U16])) =>
    match x
    | let _: A5[U8] => env.out.print("1")
    | let _: A5[U16] => env.out.print("2")
    end
