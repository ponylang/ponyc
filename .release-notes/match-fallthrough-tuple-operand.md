## Fix false `match` conflicts between a tuple case and a case of another type

When a `match` consumes its operand, one case can use the value in its guard, fail, and leave a later case to take the same value. The compiler rejects the `match` if the later case could then hold the value with a capability that isn't safe anymore. It did so even where no value could reach both cases, when one of the two matched a tuple:

```pony
class C
  new iso create() => None

primitive Check
  fun apply(x: Any val): Bool => false

primitive P
  fun f(x: (C iso | (C iso, U32))) =>
    match consume x
    | let a: C val if Check(a) => None
    | (let c: C ref, let u: U32) => None
    end
```

This was an error, although one value can't be both a `C` and a tuple. An `Any iso` operand had the same false error when a case on `(let c: C val, let u: U32)` came before a case on `let a: C ref`. So did a case on `let a: Any val` before a case on a tuple with an element of a `\nosupertype\` type, because such a tuple isn't an `Any`. These programs now compile.

A capture of a tuple had a related false error, "this capture is unsound". The compiler couldn't tell that a generic type with a `this->` in its type argument, such as a `Box[this->A]`, isn't a tuple. It can now.
