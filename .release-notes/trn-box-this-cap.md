## Use box for this when calling a fun box method on a non-ephemeral trn

Previously, `ponyc` instantiated `this` as `ref` instead of `box` when calling a `fun box` method on a non-ephemeral `trn` receiver. When that method returned a `this->` value (such as `this->Bar ref`) or passed one to a callback, the caller could obtain a `ref` alias to a field of the `trn` object, then `consume` the `trn` object into `val` and mutate data reachable through a `val` reference.

`ponyc` now instantiates `this` as `box` when calling a `fun box` method on a non-ephemeral `trn` receiver, including unions with a non-ephemeral `trn` member, generic `trn` receivers, `match` `eq` patterns, and `addressof`. For a viewpoint-adapted `trn` receiver such as `this->Foo trn`, `ponyc` instantiates the callee's `this` as `this->Foo box` instead of `this->Foo ref`; `this->Foo box` still resolves to `val` when the enclosing receiver is `val`. When calling a `fun box` method with `.` on an ephemeral `trn^` receiver (such as `(consume f).get()` or `(recover trn Foo end).get()`), `ponyc` still instantiates `this` as `ref`. When chaining with `.>` or partially applying with `~` on a `trn^` receiver (operations that retain the receiver), `ponyc` instantiates `this` as `box`.

Code that uses a `ref` result or `ref` callback parameter from a `fun box` call on a non-ephemeral `trn` receiver or a `~` partial application on `trn^` now fails to compile. Either accept `box` when keeping the `trn` binding, or `consume` the `trn` receiver when it is not needed after the call:

```pony
class Bar
  var x: U64 = 0

class Foo
  let _bar: Bar ref = Bar
  new trn create() => None
  fun box get(): this->Bar ref => _bar

// Before
primitive Before
  fun read_field(f: Foo trn): Bar ref =>
    f.get()

// After: keep f as trn and use Bar box
primitive AfterBox
  fun read_field(f: Foo trn): Bar box =>
    f.get()

// After: consume f so the receiver is trn^ and this is ref
primitive AfterConsume
  fun take_field(f: Foo trn): Bar ref =>
    (consume f).get()
```
