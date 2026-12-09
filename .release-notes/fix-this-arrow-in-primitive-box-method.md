## Fix `this->` types in a primitive's `box` method

In a primitive's `box` methods (including a plain `fun`) and constructors, the compiler treated `this->` as if `this` could be `ref`. A primitive is never `ref`, so the compiler rejected valid code, such as aliasing a `this->A` value:

```pony
primitive P
  fun box ret_ok[A: Any #any](x: this->A): this->A =>
    let y: this->A = x
    y
```

The compiler reported `right side must be a subtype of left side`. In those methods and constructors, the compiler now treats `this` in `this->` as only `val` or `box`, and the example compiles. The compiler also accepts an intersection such as `(this->String ref & String val)` as a parameter type. It used to report `illegal type for parameter`. A trait's default method is still checked in the trait, where `this` can be `ref`, even when only primitives provide the trait. When the compiler compares two method signatures, for example to check that a primitive provides an interface, it still treats `this` as possibly `ref`.
