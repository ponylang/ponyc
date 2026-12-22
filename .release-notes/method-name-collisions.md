## Fix crashes and wrong arguments for some pairs of methods

ponyc could treat two different methods as one. A call could then pass the wrong arguments, which could segfault the program, or ponyc itself crashed.

This program segfaulted. The two traits declare different parameters for `f`, and calls through one of them passed the arguments the way the other one expects:

```pony
trait tag T1
  be f(a: (None | String | Array[U8] val), b: I32, c: String)

trait tag T2
  be f(a: I32, b: String, c: (None | String | Array[U8] val))

actor A is (T1 & T2)
  be f(a: Any val, b: Any val, c: Any val) => None

actor Main
  new create(env: Env) =>
    let t1: T1 = A
    t1.f("a", 1, "c")
    let t2: T2 = A
    t2.f(2, "b", "c")
```

ponyc crashed on a type with either of these pairs of methods, if the program called both:

- A generic method, such as `fun f[A](x: U8)`, and a method whose name looks like the generic one with a type argument, such as `fun f_U8_val(x: U8)`.
- A method such as `fun val f(x: U8)` and a bare method whose name starts with the capability, such as `fun @val_f(x: U8)`.

A method could also get the wrong tuple if its type has two traits that declare a parameter as different tuple types, and one of those types is or contains a tuple of 21 or more elements.

If you use runtime tracing, the name of a generic behavior now has two underscores before its type arguments: `f__U8_val`, where it was `f_U8_val`.
