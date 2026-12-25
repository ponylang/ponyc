## Fix release builds misapplying `\noalloc\` across intersections and unions

Release builds could reject valid programs even when no `\noalloc\` method called the failing code. This happened when a program called a bare method on an intersection such as `(T & I)` or a method on a union such as `(T | I)`, where `T` declared the method `\noalloc\` and `I` did not. The compiler checked methods on types that satisfied `I` without implementing `T` as if those methods were `\noalloc\`, and also treated calls through a union as `\noalloc\` even when those calls boxed arguments or results. That caused link-time `\noalloc\` errors for allocations, boxing, FFI calls, or bare lambda calls in unrelated methods:

```pony
trait T
  fun \noalloc\ @m(a: U128): String

interface I
  fun @m(a: U128): String

class HasT is T
  fun \noalloc\ @m(a: U128): String => "ok"

class NotT
  fun @m(a: (U128 | None)): String => recover val String(1) end

primitive P
  fun both(x: (T & I)): String => x.m(1)
  fun on_i(x: I): String => x.m(1)

actor Main
  new create(env: Env) =>
    P.both(HasT)
    P.on_i(NotT)
```

These programs now compile.

The reverse bug also occurred: release builds could accept a `\noalloc\` method that called a non-`\noalloc\` bare method through an interface (via a non-`\noalloc\` helper) when the program also contained an unrelated call on `(T & I)`. Release builds now reject those calls whether or not an unrelated `(T & I)` call exists.

Release builds also no longer reject valid `\noalloc\` calls on generic trait intersections such as `(T[U8] & I)` when another type in the program implements `T` with different type arguments (such as `T[U128]`). Valid `\noalloc\` calls also compile in any call order when an unselected `ifdef` branch contains an object literal.

Release builds now reject two cases consistently:

- A `\noalloc\` call through a non-`\noalloc\` generic helper on `(A & B)` where the type argument fails `A`'s `\noalloc\` bare method constraint, `B`'s method is not `\noalloc\`, and forwarding to a subtype's method boxes an argument or result (or a concrete subtype's own method is not `\noalloc\`). Previously this compiled only when `A` came before `B`; release builds now reject both orders. If you need this call to be `\noalloc\`, widen `A`'s constraint so `A`'s `\noalloc\` method accepts the type argument, or mark `B`'s method `\noalloc\`.
- A `\noalloc\` virtual call on a union such as `(T | U)` where calling through the union boxes a parameter into a member's signature (even if the callee does not store or return it) or boxes a member's result into the union's signature. To keep the call `\noalloc\`, give the union members matching unboxed parameter and result types, or match on the union before calling the method.
