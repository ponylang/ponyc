## Accept `\noalloc\` methods that pass a new object to a `\noalloc, noinline\` method in another package with `--thin-lto`

With `--thin-lto`, `ponyc` rejected a `\noalloc\` method that created an object and passed it to a `\noalloc, noinline\` method in another package when that callee reached a virtual call, even though the callee did not keep the object:

```pony
// lib/lib.pony
class Box
  let n: U64
  new create(n': U64) => n = n'

trait val Op
  fun run(b: Box box): U64

primitive Peek
  fun \noalloc, noinline\ apply(a: Box box, op: Op, b: Box box): U64 =>
    a.n + _run(op, b)

  fun _run(op: Op, b: Box box): U64 =>
    op.run(b)

// main.pony
use "lib"

primitive Direct
  fun \noalloc\ apply(op: Op, b: Box box): U64 =>
    Peek(Box(b.n), op, b)
```

When `op.run(b)` stayed a virtual call, `ponyc --thin-lto` rejected `Direct.apply` as performing a heap allocation. The same program now links with `--thin-lto`, matching full LTO.
