## Fix lambda captures of `this` and fields in `box` methods

In a `box` method, a lambda capture without a written type failed when its value's type was a viewpoint of `this`, as a field's type or `this`'s own type is. Capturing a field, as in `{()(x = _f): U32 => 1}`, capturing `this` itself, or capturing a tuple that held either one was rejected with errors such as `Foo box is not a subtype of Foo ref^`. Partial application through `this`, such as `this~g()`, failed the same way. All of these now compile. The captured value has the type the enclosing method sees: a `box` method's field `let _f: Foo` is captured as a `Foo box`.

The same holds for a local or parameter whose type views through `this`, captured by name or used in an object literal:

```pony
class C
  fun g(): U8 => 7
  fun f(): U8 =>
    let me = this
    let h = {()(me): U8 => me.g()}
    h()
```

`me` has the type `this->C ref`, and the lambda captures it as a `C box`.
