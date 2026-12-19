## Fix type parameters constrained by other type parameters

An `iftype` condition or method guard on a type parameter whose constraint is another type parameter failed with "type parameter constraint has no valid capability", even though the program was valid:

```pony
class G[A: Any val, B: A]
  new create() => None
  fun f(b: B): String =>
    iftype B <: Stringable val then b.string() else "no" end

actor Main
  new create(env: Env) => env.out.print(G[U8, U8].f(3))
```

`iftype U <: T`, with `T` and `U` both constrained, failed with the same error. So did a type parameter whose constraint is a later type parameter with an `&` constraint, such as `class G[C: B, B: (A & Stringable val), A: Any val]`, with no `iftype` at all. These programs now compile.

The `iftype` example above now also compiles when the constraints form a cycle, as in `class G[A: B, B: A]`. A cycle like that constrains nothing, so calling a method on a `B` outside such an `iftype`, as in `fun f(b: B): String => b.string()`, is an error: "couldn't find 'string' in 'B'". The compiler used to crash on that call instead.
