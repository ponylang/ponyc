# Implications

These follow from the principles in PRINCIPLES.md but aren't principles themselves.

## Object literals

### An object literal written once is one type

An object literal written once in a trait's code is one type in every type that provides the trait. The same holds for a lambda, which is written as an object literal.

This follows from two principles in PRINCIPLES.md. By the Traits principle, a trait's code means the same thing in every type that provides the trait as it does in the trait. By the Object literals principle, an object literal can be swapped for the named class it stands for, and a named class declared once is one type.

When an object literal in a generic trait's code mentions the trait's type parameter, it is one type for each type argument: every type that provides the trait with the same type argument uses the same type. This follows from the same two principles. By the Object literals principle, the literal can be swapped for the named class it stands for, and that class takes the trait's type parameter as its own. A generic class is one type for each type argument. By the Traits principle, the literal means the same in every type that provides the trait with a given type argument.

`is` checks identity: whether two values are the same object. It doesn't compare types. An object literal that captures nothing has no fields, so it has one object. For it, being one type means `is` is true wherever the code runs. An object literal that captures values makes a new object each time it is evaluated, so `is` is false between two calls even within one type. For it, being one type doesn't show in what the program does.

This prints "true". Both calls evaluate the object literal written once in `T`, so they give the same object:

```pony
trait T
  fun m(): T val => object val is T end

class C1 is T
  new create() => None

class C2 is T
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print((C1.m() is C2.m()).string())
```

A lambda works the same way. This prints "true":

```pony
trait L
  fun app(f: {(U64): U64} val): {(U64): U64} val => f
  fun g(): {(U64): U64} val => app({(x) => x + 1})

class D1 is L
  new create() => None

class D2 is L
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print((D1.g() is D2.g()).string())
```

## Literals

### A literal typed by a trait's type parameter isn't checked against each type argument

A numeric literal in a trait's default method whose type is the trait's type parameter is checked once, in the trait, against the parameter's constraint. A type that provides the trait with a narrower type argument runs the same code, so a literal out of range for that argument isn't an error. Its value wraps, as it does in a generic function called with that type argument.

This follows from the Traits principle in PRINCIPLES.md. A trait's code means the same thing in every type that provides the trait as it does in the trait, and if it compiles in the trait, it compiles in every type that provides the trait. In the trait, `A` can be `U64`, so `300` is a valid literal there.

This prints "44 300 44":

```pony
trait T[A: (Real[A] val & Number)]
  fun f(): A => 300

class C is T[U8]
  new create() => None

class D is T[U64]
  new create() => None

primitive G
  fun g[A: (Real[A] val & Number)](): A => 300

actor Main
  new create(env: Env) =>
    env.out.print(C.f().string() + " " + D.f().string() + " " + G.g[U8]().string())
```

## Structs

### A struct can take a trait's default method only if the method uses `this` only to call methods on it or to compare it

A struct that provides a trait can take a default method whose body uses `this` only as the receiver of a call, or compares it with `is`, `isnt`, or `digestof`. The value of a chain on `this`, such as `this.>g()`, counts as `this`. A local bound to `this`, `let` or `var`, holds the struct as a value of the trait's type, so binding `this` to a local is a use the struct can't make. A body that uses `this` any other way can't be taken by a struct: one that returns it, stores it, passes it as an argument, or partially applies a method on it (`this~g()`). The struct has to define that method itself.

This follows from the Traits principle and the `let` and `var` principle in PRINCIPLES.md, and a fact about structs. A trait's code means the same thing in every type that provides the trait as it does in the trait, where `this` is a value of the trait's type. A struct is not a subtype of the traits it provides, so a struct value can't be a value of the trait's type. A local bound to `this` is a value of the trait's type: a `var` has to be, since it can be assigned any value of the trait, and by the `let` and `var` principle a `let` has the same type. Calling a method on `this` or comparing its identity doesn't need it to be one. Every other use does.

This compiles and prints "n true":

```pony
trait T
  fun n(): String => "n"
  fun f(): String =>
    this.n() + " " + (this is this).string()

struct S is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(S.f())
```

This is rejected with "a struct can't inherit a method that uses 'this' as a value":

```pony
trait T
  fun g(): U8 => 7
  fun ref f(): U8 =>
    let l = this~g()
    l()

struct S is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(S.f().string())
```
