## Fix a compiler crash and a repeated error for a `try` with a jump in it

`ponyc` only finds some errors when it generates code, such as a tuple as an argument of a C function in a generic method. If such an error was in the value of a `return` in a `try` or a `with`, and the value of that `try` or `with` is used, `ponyc` crashed:

```pony
fun f[A: Any val](a: A): U32 =>
  try return (@take(a); x()?) else 2 end
```

If the error was in the `then` clause of a `try`, and a `return`, a `break` or a `continue` left the `try`, you got the error twice.

You now get one error in both cases.
