## Reject generic local and field types that can be `iso^` or `trn^`

The compiler accepted a local or field declared as `T^` when `T` is a type parameter that can be `iso` or `trn`, such as `T: Inner #send` or an unconstrained `T`. Reading such a local gave a `T`, not an alias of it, so with `Inner iso` as the type argument, two reads gave two `Inner iso` references to the same object. This program compiled and exited with code 42:

```pony
use @pony_exitcode[None](code: I32)

class Inner

primitive P
  fun dup[T: Inner #send](x: T): (T, T) =>
    let y: T^ = consume x
    let a: T = y
    let b: T = y
    (consume a, consume b)

actor Main
  new create(env: Env) =>
    let t = P.dup[Inner iso](recover Inner end)
    if t._1 is t._2 then @pony_exitcode(42) end
```

Now the compiler rejects the program with `Invalid type for field of assignment`, as it already rejected `let y: Inner iso^`. A note says that the type, or an element of it, is `iso^` or `trn^` for some type arguments or receiver. The compiler reports the error at each assignment to the local or field. A field initialiser counts as an assignment in each constructor, so the compiler reports it once for each constructor, at the field. The same rule covers:

- tuple and union types that contain such a type, such as `(T^, U8)` or `(T^ | None)`
- a viewpoint type whose left side can be `ref`, `trn` or `iso`, such as `ref->T^`, `R->T^` for a type parameter `R: Any #read`, or `this->T^` in a `fun box` of a class or actor
- a type alias that expands to such a type, such as `Eph[T]` for `type Eph[X] is X^`
- an assignment from outside a generic class to a field whose type becomes `T^` through a type argument, such as `foo.f = consume x` where `foo` is a `Foo[T^]`

The compiler rejects these in the generic code itself, so a program that used only type arguments such as `Inner val` no longer compiles either. Declare the local or field without the `^`:

```pony
// Before
let y: T^ = consume x

// After
let y: T = consume x
```

With `let y: T`, the line `let a: T = y` doesn't compile, because reading `y` gives the alias `T!`. No version of `dup` compiles: for `Inner iso`, it would return two references to one `iso` object.
