## Reject `this->` viewpoints in behaviours and constructors

A `this->` viewpoint is only valid in a `fun box` method, and `ponyc` rejected it in a `fun ref` or `fun val`. It accepted it, though, in a behaviour, in a constructor written without a capability, and in a `new box` constructor:

```pony
class C
  new create(x: this->String ref) =>
    let y: this->String ref = x

actor A
  be foo(x: this->String val) => None
```

Each `this->` here is now a compile error: `can only use 'this' for a viewpoint in a box function`. A `this->` viewpoint makes a `fun box` signature follow the capability of the receiver it is called on. A behaviour or constructor has one fixed receiver: `this` is `ref` there, and `ref->T` is `T`, so remove `this->`:

```pony
class C
  new create(x: String ref) =>
    let y: String ref = x

actor A
  be foo(x: String val) => None
```
