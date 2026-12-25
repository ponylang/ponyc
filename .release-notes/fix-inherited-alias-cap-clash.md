## Reject inherited methods with conflicting type-alias capabilities

A type alias can apply a capability to a type parameter without changing which type parameter it refers to, as in `Id[A] val` where `type Id[A: Any #any] is A`. When a type inherited a method with the same name from two traits, `ponyc` ignored capability changes applied to a type parameter through a type alias. As a result, a class could inherit a default body from one trait under a conflicting signature from another and turn a `ref` into a `val`:

```pony
type Id[A: Any #any] is A

trait T1[A: Any #any]
  fun f(x: box->A): box->(Id[A] val)

trait T2[A: Any #any]
  fun f(x: box->A): box->A => consume x

class C[A: Any #any] is (T1[A] & T2[A])
```

`ponyc` now rejects `C` with a clashing method error regardless of the order of the types after `is`. It also rejects differing capabilities applied through a type alias in parameter types, return types, guarded method signatures, and method type parameter constraints, as well as `#send*` and `#any*` ephemerality differences (`A!` versus `A` or `A^`). When two traits provide `iftype` specializations whose guards differ in ephemerality or capabilities applied through a type alias, `ponyc` now treats those guards as distinct and rejects a type whose provided traits do not supply the same set of guards.

Programs that compiled before only because the compiler ignored differing capability changes on the same type parameter now fail with a clashing method error. To fix the error, align the capability in the traits or define the method locally in the implementing type.

Before:

```pony
type Id[A: Any #any] is A

trait T1[A: Any #any]
  fun f(x: box->(Id[A] ref)) => None

trait T2[A: Any #any]
  fun f(x: box->(Id[A] val))

class C[A: Any #any] is (T1[A] & T2[A])
```

After:

```pony
type Id[A: Any #any] is A

trait T1[A: Any #any]
  fun f(x: box->(Id[A] val)) => None

trait T2[A: Any #any]
  fun f(x: box->(Id[A] val))

class C[A: Any #any] is (T1[A] & T2[A])
```

An inheriting type still compiles without a clash when two traits' methods have differing capability changes that produce the same capability and ephemerality for every capability the type parameter's constraint permits. For example, `box->(Id[A] val)` matches `box->A` when `A: Any val` (including when instantiated with a concrete type such as `String val`), and `A^` and `A!` match `A` on `A: Any val` and `A: Any ref`. A constraint that permits `iso` also accepts `iso^`, and one that permits `trn` also accepts `trn^`. A constraint that permits `box` also accepts `trn` and `trn!`, and one that permits `tag` also accepts `iso` and `iso!`. As a result, `box->(Id[A] box)` clashes with `box->A` when `A: Any box`, `box->(Id[A] tag)` clashes with `box->A` when `A: Any tag`, and `A!` clashes with `A` when `A: Any #read`.
