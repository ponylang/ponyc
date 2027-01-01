## Reject calls on an intersection if viewpoints leave no single type for the result

When you call a method on an intersection like `(A & B)`, the result has to be what both methods return. In the three kinds of calls below, viewpoints such as `T->C ref` leave no single type for it. `ponyc` accepted these calls and used the type that one of the methods returns. They're errors now: "the 'f' methods return types that can't be combined into one type".

In the first kind, the methods return one class, read through different type parameters:

```pony
class Boxed
class C

interface A[T: Boxed #read]
  fun f(): T->C ref
  fun a()

interface B[U: Boxed #read]
  fun f(): U->C ref
  fun b()

primitive Example
  fun apply[T: Boxed #read, U: T](x: (A[T] & B[U])) =>
    x.f()
```

A `U` always has the capability of a `T` here, so the result could be a `T->C ref` or a `U->C ref`, and nothing says which.

In the second kind, a method returns a type read through a viewpoint, and for some capabilities of the viewpoint it doesn't go with the other type:

```pony
interface I1
  fun i1()

interface I2
  fun i2()

interface A[X: Any #any]
  fun f(): X
  fun a()

interface B[X: Any #any]
  fun f(): X
  fun b()

class Example
  fun apply(x: (A[this->I1 ref] & B[I2 val])) =>
    x.f()
```

If `this` is a `ref`, the result would have to be a `ref` and a `val` at the same time. This is an error in a method of a primitive too, even though `this` is never a `ref` there.

In the third kind, the viewpoint's type parameter can't have a type argument, as with `N: (Key val & Boxed val)` for two classes. An `N->I1 ref` doesn't go with an `I2 val` then. It still goes with an `N->I2 ref`, which has the same viewpoint and capability. If `ponyc` can't tell whether there is a type argument, the error says so.

To fix any of them, give the value one of the types first. In the first example, that's:

```pony
primitive Example
  fun apply[T: Boxed #read, U: T](x: (A[T] & B[U])) =>
    let a: A[T] = x
    a.f()
```

There's also a limit for long viewpoints. If one method returns a type read through seven type parameters with `#read` constraints, such as `O1->O2->O3->O4->O5->O6->O7->I1 ref`, and the other one returns an `I2 box`, the call is an error: "the 'f' methods return types that have too many combinations to check". The same fix works.
