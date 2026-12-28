## Fix the type of a value leaving an `iftype` that narrows its type parameter's constraint

In the `then` branch of `iftype A <: C box`, a value of a type parameter `B: A` is a `C box` too. When it left the branch, `ponyc` treated it as a plain `B` again, although a value of `A` leaves as a `C box`. This program didn't compile:

```pony
class C
  fun box m() => None

primitive P
  fun f[A: C #any, B: A](a: A, b: B) =>
    let s = iftype A <: C box then b else C end
    let x: C box = s
```

Now `s` is a `C box`. It is one for `B: A!` and `B: (A & Foo #any)` too, and for `B: (A | String val)` it's a `(C box | String box)`. If `B` only has `A` in a type argument, like `B: Array[A] ref`, it still leaves as a `B`.

If you need the value as a `B` after the `iftype`, or need something that only `B`'s own constraint has, give the result a type. `Q` compiled before, and now it's an error, because `mark` is in `Foo` and not in `Bar`:

Before:

```pony
interface Foo
  fun mark() => None

interface Bar
  fun bar() => None

primitive Q
  fun f[A: Foo #read, B: A](b: B) =>
    let s = iftype A <: Bar box then b else b end
    s.mark()
```

After:

```pony
interface Foo
  fun mark() => None

interface Bar
  fun bar() => None

primitive Q
  fun f[A: Foo #read, B: A](b: B) =>
    let s: B = iftype A <: Bar box then b else b end
    s.mark()
```

A type is also the way to keep the capabilities of the types in a union. With `A: C trn` and `B: (A | K val)`, the result of `iftype A <: C trn then consume b else None end` is a `(C tag | K tag | None)` once it's assigned, so even the `K val` is only a `K tag`. With `let s: (B | None) = iftype ...`, you still have the `B`.

The type has to be on the `iftype` itself. If the `iftype` is in an `if`, a `recover` or a tuple, put it in a `let` with a type first. That's also what to do with a tuple that has the value in it, like `iftype A <: Bar box then (b, U8(1)) else (b, U8(2)) end`. If a lambda in the branch uses `b` and needs a `B`, write the type of the capture, like `{()(x: B = b) => x.mark()}`. In an object literal, use a field with a type, like `let x: B = b`. `b~mark()` in the branch is an error now too, and a lambda like that one takes its place.

If the condition has a struct or a bare type, a result like `iftype A <: S1 ref then b else None end` needs a type as well, like `(B! | None)`, because a struct or a bare type can't be in a union. So does an `iftype` in the branch of another one, if its condition has a type that's only valid because of the outer condition, like `H[A] val` with `interface H[T: Foo #any]` where only the outer condition says that `A` is a `Foo`.

If you already turned the result into a `C box` yourself, you don't need to anymore. `s as C box` is an error now, and so is the `else` of a `match` that has a case for each type the result can be. Take those out.

This also fixes an error about a struct or a bare type in a union that you got for a value of an `(A | None)` that left the branch of an `iftype` with a struct or a bare type in its condition. That value keeps its type now.
