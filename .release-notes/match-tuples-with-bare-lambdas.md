## Fix `match` and `as` rejecting tuples with a bare lambda

You couldn't use `match` or `as` on a tuple that had a bare lambda in it, or on a union with such a tuple. The compiler rejected programs such as this one with "a match operand cannot have a bare type". They compile now, and the type of the bare lambda decides which case matches:

```pony
type Get is @{(): U32}
type Add is @{(U8): U32}

actor Main
  new create(env: Env) =>
    let x: ((Get, U8) | (Add, U8)) = (@{(n: U8): U32 => n.u32() + 100}, 1)
    match x
    | (let f: Get, _) => env.out.print("get " + f().string())
    | (let f: Add, let n: U8) => env.out.print("add " + f(n).string())
    end
```

It prints `add 101`.

A bare lambda that isn't in a tuple still can't be matched, and a pattern still can't have a bare lambda as a value to compare with. It's also an error if a pattern has a bare lambda type, and a tuple of the same size in the matched type has another one in the same place that looks the same when the program runs. Two of them look the same if they only differ in a `^` that isn't in a type argument, such as `@{(): String iso}` and `@{(): String iso^}`. The types of the other elements make no difference.

## Fix calls through an intersection of traits that return tuples in unions

If two traits return a union with a tuple, and the tuples can't have a value in common, a call through the intersection of the traits returns what else the unions have in common. In this program, that's a `U16`:

```pony
interface val Named
  fun name(): String

class Plain

trait T1
  fun f(): ((Plain, U8) | U16)

trait T2
  fun f(): ((Named, U8) | U16)

class Both is (T1 & T2)
  fun f(): U16 => 5

actor Main
  new create(env: Env) =>
    let both: (T1 & T2) = Both
    let r: U16 = both.f()
    env.out.print(r.string())
```

The compiler crashed on programs like this one. It happened when the common type was a number, a `Bool` or a tuple. It compiles now, and prints `5`.

If the two tuples had different bare lambda types, such as `@{(): U32}` and `@{(U8): U32}`, you got the error "the 'f' methods return types that can't be combined into one type" instead. These programs compile now too. So does a call on a union of two classes with a number literal as an argument, if the parameters are unions like these with one number type in common.

There was also a case where the call returned a wrong value. If one trait returned `Any val`, and the other a union of a number and a tuple that could have a struct or a `\nosupertype\` class in it, such as `(((A | B), U8) | U16)`, the caller could read the tuple as a number. It gets the tuple now.
