## Stop applying outer type constraint rules inside lambda types

Previously, `ponyc` applied outer type-constraint and `iftype` right-hand-side rules to the parameter types, return type, and type-parameter default arguments inside a lambda type (`{...}`) or bare lambda type (`@{...}`). That caused three bugs:

- Valid tuple types inside lambda types and bare lambda types in type-parameter constraints (such as `class C[A: {((U8, U8))} val]`, `class C[A: {(): (U8, U8)} val]`, `class C[A: @{((U8, U8))}]`, and `class C[A: {[B = (U8, U8)](B)} val]`) failed to compile with `tuple types can't be used as type constraints`.
- Valid viewpoint (`->`) types inside lambda types and bare lambda types in constraints and `iftype` right-hand sides (such as `fun box f[A: {(this->String ref)} val]()` and `iftype A <: @{(this->String ref)}`) failed to compile with `arrow types can't be used as type constraints`.
- Invalid capability sets inside lambda-type and bare-lambda-type parameter types, return types, and default type arguments inside constraints and `iftype` right-hand sides (such as `class C[A: {(String #read)} val]` or `iftype A <: @{(String #read)}`) were accepted when uninstantiated.

`ponyc` now accepts tuple types and viewpoint (`->`) types in those positions and rejects capability sets there. Type-constraint rules still apply to the lambda type's own outer capability (such as `class C[A: {()} #read]`) and to the constraints of type parameters declared by the lambda type itself (such as `class C[A: {[B: String #read](B)} val]`).

Capability sets in parameter types, return types, or type-parameter default arguments of lambda types or bare lambda types inside constraints or `iftype` right-hand sides no longer compile. Replace the capability set with a concrete capability or introduce a type parameter on the lambda type:

```pony
// Before
class C[A: {(String #read)} val]

// After (concrete capability)
class C[A: {(String box)} val]

// After (type parameter on the lambda type)
class C[A: {[B: String #read](B)} val]
```
