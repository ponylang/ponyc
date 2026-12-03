## Fix subtyping of intersections with `\nosupertype\`, struct, or bare lambda members

`ponyc` accepted some intersection types as subtypes of an interface although no member of the intersection was one. A `\nosupertype\` class, a struct, or a bare lambda can't be a subtype of a non-bare interface on its own. But an intersection of them was accepted as a subtype of `Any` or of any other interface with no methods. For example, with a `\nosupertype\` class `N1`, a value of type `(N1 & N1)` could be assigned to `Any`. In a generic function, `iftype A <: Any #any` was true when `A` was `(N1 & N1)` and false when `A` was `N1`. A `match` pattern such as `let x: Box[(N1 & N2)]` compiled, although `ponyc` rejects `let x: Box[N1]` with `this pattern can never match`.

Against an interface `I` with methods, a `\nosupertype\`, struct, or bare lambda member could also give the intersection a capability that no other member has. For example, with a struct `S` and a class `T` that provides `I`'s methods, `(S ref & T box)` was accepted as `I ref`. But `T box` is the only member that provides `I`'s methods, and `box` is not a subtype of `ref`. An `iftype` condition on such a type, such as `iftype A <: I ref` with `A` set to `(N ref & T box)` for a `\nosupertype\` class `N`, was true and is now false.

No value can have an intersection type that includes a struct or a bare lambda, so only the `\nosupertype\` case let a value escape at run time.

`ponyc` now rejects these programs. For example, this code no longer compiles:

```pony
class \nosupertype\ N1

primitive P
  fun apply(n: (N1 & N1)): Any =>
    n
```

`ponyc` reports a subtype error at the conversion, such as `function body isn't the result type` or `right side must be a subtype of left side`.

A `\nosupertype\`, struct, or bare lambda member also no longer changes the result through its position in the intersection. `(S val & T1 ref & T2 ref)`, where `T1` and `T2` together provide `I`'s methods, is now accepted as `I ref`, as `(T1 ref & T2 ref & S val)` already was.

`ponyc` also no longer rejects some `match` patterns that can match. In a generic function with type parameters `X: Any #any`, `A`, and `B`, matching a `Box[X]` against `let x: Box[(A | B)]` failed with `this pattern can never match`, although `A`, `B`, and `X` can all be the same type. The same happened for some intersections and arrows that contain type parameters, such as `let x: Box[(A & D)]` when `X`'s constraint requires a method that `D` lacks. These patterns now compile, and the match is decided at run time.
