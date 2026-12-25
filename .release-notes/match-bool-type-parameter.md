## Fix a `match` with a type parameter not being exhaustive

If the type of a value had a type parameter in it, some `match` expressions weren't exhaustive although their cases cover everything. This happened with a case for `Bool`, and with a tuple:

```pony
class A
primitive N

primitive P
  fun bool_case[U: (Bool | A ref)](y: U): U32 =>
    match \exhaustive\ y
    | let b: Bool => 1
    | let a: A => 2
    end

  fun in_a_tuple[U: (U8 | A ref)](y: U): U32 =>
    match \exhaustive\ (y, N)
    | (let b: U8, let n: N) => 1
    | (let a: A, let n: N) => 2
    end
```

`ponyc` gave the error "match marked \exhaustive\ is not exhaustive" for both. Without `\exhaustive\`, the type of the `match` had a `None` in it. Now both are exhaustive, as they already were without the type parameter.

If you added an `else` to such a `match`, you now get an error, because that code can't run. Remove it:

```pony
primitive Q
  // Before
  fun f[U: (Bool | A ref)](y: U): U32 =>
    match y
    | let b: Bool => 1
    | let a: A => 2
    else
      0
    end

  // After
  fun g[U: (Bool | A ref)](y: U): U32 =>
    match y
    | let b: Bool => 1
    | let a: A => 2
    end
```

A further case after the ones that cover everything is an error too. That is also new if you wrote the cases `true` and `false` in place of `let b: Bool`. You can also get an error where you handled the `None`.
