## Reject `^` in a type parameter constraint that comes through a type alias or is written on a lambda type

Pony doesn't allow an ephemeral (`^`) type in a type parameter constraint, and the compiler already rejected one written directly, such as `[A: String iso^]`. It accepted the same constraint when the `^` came through a type alias, or when it was written on a lambda type. The compiler now rejects both:

```pony
type Ephem is String iso^
type Eph[X] is X^

class C1[A: Ephem]                            // now an error
class C2[A: Eph[String iso]]                  // now an error
class C3[A: (Eph[String iso] | String val)]   // now an error
class C4[A: {()} iso^]                        // now an error
```

For a type alias, the error reads "can't use an ephemeral (^) type in a type parameter constraint, including through a type alias". For a lambda type, it's the existing "can't specify ephemeral (^) in a type parameter constraint". A capability applied to such an alias keeps the `^`, so `[A: Ephem val]` is rejected too. Write the constraint without the `^`:

```pony
class C1[A: String iso]
```

A constraint such as `[T: Ephem]` admits only `String iso^`, so a function that relied on it can take the concrete type instead:

```pony
// Before
fun f[T: Ephem](a: String iso): T! => consume a

// After
fun f(a: String iso): String iso^ => consume a
```

`^` stays valid where it was valid before: on an `iftype` right side (`iftype A <: Ephem`), inside a type argument (`[A: Producer[String iso^]]`), and in a lambda type's return type. An alias with `!` applied, such as `[A: Ephem!]`, is also still valid, because `(String iso^)!` is `String iso`.

The compiler also now reports a tuple or an arrow that reaches a constraint through a type alias even when nothing uses the type parameter. Before, `fun f[A: TT]()` with `type TT is (U8, U8)` compiled, and only a use of `A` produced the error. The error now comes once, from the type parameter's definition, instead of once for each use outside an `iftype` that narrows the type parameter.
