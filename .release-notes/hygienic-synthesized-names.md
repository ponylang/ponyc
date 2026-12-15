## Fix names in a program clashing with parameters of methods the compiler adds

The compiler adds some methods that a program doesn't write: `eq` and `ne` on a primitive, `runtime_override_defaults` on `Main`, and the `apply` method of a lambda type such as `{(U8): None}`. Their parameters had ordinary names: `that`, `rto`, and `p1`, `p2` and so on. A name that matched one of these names, or differed from it only by case, made the compiler reject the program. The name could be a member of the primitive or of `Main`, or a `use` alias in the same file. These programs used to be rejected:

```pony
primitive P
  fun tHat(): U8 => 1   // can't reuse name 'that'
```

```pony
use p1 = "collections"

class C
  fun f(cb: {(U8): None}) => None   // can't reuse name 'p1'
```

Now these parameters have names that a program can't write, so they can't clash with a name in a program. Documentation, hover, signature help, the agent server and C export headers still show them as `that`, `rto`, `p1` and so on.

A program can no longer pass these parameters by name, including in a partial application. Pass the argument by position instead:

```pony
// Before
P.eq(where that = P)
cb(where p1 = 1)

// After
P.eq(P)
cb(1)
```

The compiler now rejects a call that passes one of these parameters by name with this error:

```text
'that' is a parameter of a method the compiler adds, so it can't be passed by name; pass it by position
```
