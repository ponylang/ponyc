## Fix captures that lost the alias of a type parameter

A lambda, an object literal or a partial application couldn't capture a value whose type is the alias of a type parameter, such as `X!`. The capture was given the type `X`, and the value's `X!` doesn't fit in an `X`:

```pony
primitive P
  fun f[X](x: X!) => {()(x) => None}()
```

```
argument not assignable to parameter
    argument type is X #any !
    parameter type requires X #any ^
```

Capturing an `x: X` by name failed the same way, because the capture is an alias of `x`. So did an `X!` inside a union, a tuple or a type argument, as in `Array[X!]`, and a bound argument of a partial application:

```pony
class C
  fun g[X: Any #any](x: X!) => None

primitive P
  fun f[X: Any #any](c: C, x: X!) => (c~g[X](x))()
```

These now compile, and the capture keeps the `!`.

Some programs that compiled because of this bug are now errors. The compiler ignored a `!` or `^` that was written on a type parameter in a capture's type, and now it counts.

A capture declared as `X!` is an alias, so it can't be used as an `X`:

```pony
class K
  var n: U64 = 0
  fun ref inc() => n = n + 1

primitive P
  fun f[X: K iso](x: X) => {ref ()(y: X! = consume x) => y.inc()}()
```

Declare the capture as `y: X` instead. In the same way, an `Array[X]` can't be captured as an `Array[X!]` or an `Array[X^]`.

A capture can't be declared as `X^` when `X` can be `iso` or `trn`, on its own or as a member of a union or tuple. A local variable or a field can't have such a type, and the compiler already rejected a capture declared as `String iso^`. Remove the `^` from the capture:

```pony
// Before
{()(y: X^ = consume x) => None}

// After
{()(y: X = consume x) => None}
```

An object literal with a behaviour can't use a parameter declared as `X^`, or as a type alias for it, as an `X` in one field initialiser and then consume it in another. That gave the same `iso` to both:

```pony
primitive P
  fun f[X: Any #send](x: X^): Any tag =>
    object
      let a: X = x
      let b: Any tag = consume x
      be go() => None
    end
```
