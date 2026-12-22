## Fix some crashes and wrong values when a type implements a trait's method with a different signature

A type can implement a method of a trait or interface with a method that accepts more types. It can also implement two traits that declare different parameters for one method, if its own method accepts both.

Sending a message to an actor through a trait could segfault the program if two traits declared a behavior's parameter as two classes with different fields:

```pony
class Foo
  let n: U64 = 1
  let s: String = "foo"

class Bar
  let s: String = "bar"
  let n: U64 = 1

trait tag T1
  be f(a: Foo iso)

trait tag T2
  be f(a: Bar iso)

actor A is (T1 & T2)
  be f(a: (Foo iso | Bar iso)) => None
```

It could also segfault with one trait, if the trait declared the parameter as a union of tuples and the actor's behavior took a tuple. These messages now arrive correctly.

ponyc could crash if an actor used a `fun tag` to implement a trait's behavior that takes parameters. Such a program now compiles.

A method could return a wrong value if one trait declared two parameters as `iso`, another declared them as `ref`, and the type's own method accepted a wider type for some other parameter, like `n` here:

```pony
class Foo
  var v: U64 = 0

trait T1
  fun ref f(a: Foo, b: Foo, n: U8): U64

trait T2
  fun ref f(a: Foo iso, b: Foo iso, n: U8): U64

class C is (T1 & T2)
  fun ref f(a: Foo, b: Foo, n: Any val): U64 =>
    a.v = 1
    b.v = 2
    a.v
```

If you called `f` through `T1` with one object for both `a` and `b`, it could return `1`. It now returns `2`.
