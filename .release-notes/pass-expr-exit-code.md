## Fix `ponyc` exiting with 0 after an error when `--pass` stops it early

With `--pass expr`, `--pass completeness`, `--pass verify` or `--pass final`, `ponyc` could print an error and still exit with 0. That happened when the error was in an argument of a call that infers its type arguments, and the argument had a type in spite of the error:

```pony
primitive P
  fun arr[A: Any val](x: Array[A]) => None

  fun f(c: Bool, a: Array[U8]) =>
    arr(while c do break (let n: U8 = ""; a) else a end)

actor Main
  new create(env: Env) =>
    None
```

`ponyc` now exits with 255 for these programs, as it does for other errors. A full build already failed.

If you use the `pony_compiler` library with a limit such as `PassExpr` or `PassFinaliser`, you now get the errors for these programs. Before, you got a `Program`.
