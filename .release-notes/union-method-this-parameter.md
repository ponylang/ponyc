## Fix compiler crash on a method call on a union with `this->` in a parameter

The compiler crashed if you called a method on a union and the parameters of its members' methods had the same type only for the receiver that you have:

```pony
class Holder[A]
  new create() => None

class C
  fun f(x: Holder[this->String ref] ref): String => "C"

class D
  fun f(x: Holder[String ref] ref): String => "D"

actor Main
  new create(env: Env) =>
    let x: (C ref | D ref) = C
    env.out.print(x.f(Holder[String ref]))
```

`x` is a `ref`, so `this->String ref` is `String ref`, and both methods take the same type. This compiles now, and prints `C`.
