## Fix the garbage collector freeing live data with `iso!` and `trn!` type arguments

The garbage collector could free data that was still in use. This happened when a program used a generic type both with an `iso` or `trn` type argument and with the alias of that type argument, such as `Cell[A]` and `Cell[A!]` in generic code where `A` is `String iso`. The program then crashed or read wrong data.

`match` also took the two types for one. A value of type `G[String iso!]` matched `G[String iso]`, though they are different types:

```pony
class G[A]

class Make[A]
  fun apply(): G[A!] ref => G[A!]

actor Main
  new create(env: Env) =>
    let a: Any ref = Make[String iso]()
    match a
    | let _: G[String iso] ref => env.out.print("iso")
    | let _: G[String iso!] ref => env.out.print("iso!")
    end
```

This printed `iso`. It now prints `iso!`.

A program that passes an `iso^` or `trn^` type argument to a generic type or method can now take the wrong case of a `match`, if the generic code uses `A!` inside another type argument, such as `G[A!]`. The case then reads the value as another type. Passing `iso^` and `trn^` type arguments was already unsound, and we plan to make the compiler reject them unless a type parameter allows them. Until then, use `iso` and `trn` type arguments in such code.
