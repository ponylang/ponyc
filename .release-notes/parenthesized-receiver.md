## Fix parentheses around a receiver changing what an expression means

Putting parentheses around the receiver of a `.`, `~`, `.>` or a call could change what your program did, or make `ponyc` reject it. Now `(x).foo()` means the same as `x.foo()`, apart from the exceptions at the end of this note.

Parentheses around a type name made an extra object. This program printed `create` twice, and now prints it once:

```pony
use @printf[I32](fmt: Pointer[U8] tag, ...)

class C
  new create() => @printf("create\n".cstring())

actor Main
  new create(env: Env) =>
    let c = (C).create()
```

Calling a type name in parentheses could run a different method. If `create` has parameters and all of them have defaults, `(C)(3)` meant `C.create().apply(3)`. It now means `C.create(3)`, the same as `C(3)`. That is an error if the argument only fits `apply`. If you want the old behavior, write it out:

```pony
// Before
(C)(3)

// After
C.create()(3)
```

`ponyc` also rejected these valid programs, which now compile:

```pony
class C
  var i: I32 = 0
  var s: String
  var b: String iso = recover String end

  new create() =>
    // Assigning a field through `(this)` in a constructor
    (this).s = "a"

  fun get(): I32 => i

  // Consuming a field through `(this)`
  fun ref consumed() => b = P.pass_through(consume (this).b)

primitive P
  fun pass_through(s: String iso): String iso^ => consume s

  // Calling a method on an object from outside a `recover`
  fun recovered(c: C ref): I32 => recover val (c).get() end

  // Calling a method on an array literal without a written element type
  fun iterate(): Iterator[U8] => ([1; 2]).values()

  // Parentheses around the method instead of the receiver
  fun called(c: C): I32 => (c.get)()
```

Parentheses still make a difference in these cases:

- A local or field that has a declared type but no value, because it isn't assigned yet or was consumed, can be used to call a constructor of that type: `let x: C = x.create()` compiles. This doesn't work with parentheses around the local or field, around `this`, or around the method, so `let x: C = (x).create()`, `f = (this).f.create()` and `f = (f.create)()` are still errors when `x` or `f` has no value.
- A negation outside the parentheses doesn't count when a number's range is checked. `let i: I8 = -(128)` and `let i: I8 = (128).neg()` are still errors, because 128 is out of range for an `I8`. `let i: I8 = -128` and `let i: I8 = 128.neg()` compile.
- Calling a partial application in parentheses, as in `(x~foo)(1)`, is still an error. `x~foo(1)` makes a partial application, and `x.foo(1)` calls the method.
- A package name can't be in parentheses: `(pkg).C.create()` is still an error.
