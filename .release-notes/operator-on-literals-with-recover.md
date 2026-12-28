## Fix a crash when an operator on numbers has a `recover` with another type in it

If both sides of an operator were number literals and the right one was in a `recover`, the compiler didn't check the types of the other values in that `recover`. So it didn't report an error for programs like this one, where the `U8` can't be added to an `F64`:

```pony
let r: F64 = 3 + (recover val if some then 2.5 else U8(7) end end)
```

Depending on the operator, `ponyc` stopped with "Module verification failed", or the program crashed or calculated with a wrong number. Now that's a compile error at the `recover`, the same one you get with `F64(3)` on the left side. An array on the right side, like `3 + [1.5; 2.5]` for an `(F64 | Array[F64])`, is an error now too.

Some programs that worked are errors now, because the same operator with a typed number on the left side always was one. You can't use a `recover` to `box` or `tag` on the right side anymore, or a `recover` to `tag` on the left side or after a unary `-`:

```pony
// Before
let r: F64 = 3 + (recover tag 2.5 end)

// After
let r: F64 = 3 + (recover val 2.5 end)
```

The same goes for an `iftype` whose branches have different types, if it's on the right side and in a `recover`, in a branch of an `if`, a `match` or a `try`, or in another operator like `-(iftype ... end)`. An `iftype` that is the right side itself still works:

```pony
primitive Three[A: (Real[A] val & Number)]
  // Before
  fun apply(): A => 3 + (recover val iftype A <: U8 then 1 else 2 end end)

  // After
  fun apply(): A => 3 + (iftype A <: U8 then 1 else 2 end)
```

A `recover` to `box` on the left side now works like it does with `F64(2.5)`: the result is an `F64 val`. Before, `let r: F64 = (recover box 2.5 end) + 1.5` was an error.

The left side can also be a `recover` with a number literal and a value of another type that has the same operator. The compiler now checks that like any other call on a union. With a `NumLike` whose `add` takes and returns an `F64`, `(recover val if some then 2.5 else NumLike end end) + 1.5` is an `F64`. Before, that was an error too.
