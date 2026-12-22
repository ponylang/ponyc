## Require the same signature when a bare lambda is used as a bare lambda type

A bare lambda is a C function pointer, so nothing can convert the arguments or the result of a call to it. The compiler let you use a bare lambda where a bare lambda type with a different signature was expected, as it does for ordinary lambdas. When a type in one signature is passed as a machine word and the matching type in the other is passed as a pointer, the program crashed or failed to compile with an LLVM verification error:

```pony
actor Main
  new create(env: Env) =>
    let f: @{(U32): (U32 | None)} = @{(n: U32): U32 => n}
    match f(5)
    | let x: U32 => env.out.print(x.string())
    | None => env.out.print("none")
    end
```

This program compiled, then crashed. It is now a compile error. Each parameter type and the result type must now be equivalent to the matching type in the other signature: each is a subtype of the other. The rule also applies to a bare function used as a bare lambda type, for example with `P~f()`, and to a function pointer from `addressof` that you pass to a C function. The receiver of a method in `addressof` counts as its first parameter.

Signatures that worked before because both types are passed as pointers are also rejected. That includes types that differ only in capability, such as `C box` and `C ref`, or in the `^` of a result type, such as `String iso` and `String iso^`.

Before:

```pony
let f: @{(String box): Any val} = @{(s: String box): String => s.string()}
```

After:

```pony
let f: @{(String box): Any val} = @{(s: String box): Any val => s.string()}
```

A class no longer fits a trait or an interface if a method of the class takes or returns a bare lambda type with a different signature. It is a compile error to assign or pass the class as that interface, or to list the trait after `is`. A `match` or an `iftype` on it still compiles, but can take a different branch, and an `as` can raise an error.

In the `then` branch of an `iftype` that narrows a type parameter to a trait or an interface, a bare lambda no longer fits a bare lambda type that names the type parameter. Write the trait or the interface in both. For example, after `iftype A <: T then`, write `let g: @{(T): U32} = @{(x: T): U32 => x.v()}` instead of `let g: @{(A): U32} = @{(x: A): U32 => x.v()}`.

A bare function in a class can still have a different signature from the bare function it implements from a trait or an interface.

Some correct programs also failed to compile with an LLVM verification error. They had two bare lambdas where one signature has a machine word and the other has a pointer in the same place, even though neither was used as the other's type. They now compile.

There is one exception. Two equivalent types can still be passed in different ways when a type argument fills in a union, for example `(A | U32 box)` with `U32` as `A`. If a program has a bare lambda with one of them and a bare lambda type with the other, the compiler reports "can't compile this bare lambda: the program also uses an equivalent bare lambda type that passes a parameter or the result in another way". Without the error, a call could crash. To fix it, name the union with a type alias, such as `type P[A] is (A | U32 box)`, and use `P[U32]` in both signatures. In a few rare programs the compiler doesn't detect the problem, for example when you pass a method with `addressof` or call a function pointer that a C function returned.
