## Fix a compiler crash when calling a constructor on a method result that has the receiver's viewpoint

A `this->S` in the result of a method takes its capability from the receiver of the call. If the receiver's type was a type parameter, and its type argument was a union of types with different capabilities, such as `(C ref | C val)`, calling a constructor on the result crashed the compiler:

```pony
class S
  new create() => None

interface HasS
  fun box s(): this->S ref

class C
  let _s: S = S
  fun box s(): this->S ref => _s

primitive P
  fun make[T: HasS #read](x: T): S =>
    x.s().create()

actor Main
  new create(env: Env) =>
    P.make[(C ref | C val)](C)
```

This program now compiles. The call makes a new `S`, as it already did with a type argument such as `C ref`.
