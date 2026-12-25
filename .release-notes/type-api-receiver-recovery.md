## Fix the `type_api` query of `pony-agent-server` for an `iso` and a `trn`

For a variable that's an `iso` or a `trn`, the `type_api` query had the wrong methods in `callable` and `not_callable`:

```pony
class Foo
  var n: U8 = 0
  fun ref change(x: U8) => n = x
  fun ref hold(x: Foo ref) => None
  fun iso finish() => None

class C
  fun f(x: Foo iso) =>
    x.change(1)
    x.hold(recover Foo end)
```

For the `x` in `f`, it said that you can't call `change` and `hold`, but this compiles. It also said that you can call `finish`. But that needs a value that isn't in a variable anymore, such as `consume x`. For a value like that, most of the methods that you can call were in `not_callable`.

Now `change` and `hold` are in `callable`, and `finish` is in `not_callable`. You can call `hold` only with some arguments, so its parameter has the new field `argument_caps`. It has the capabilities that the argument can have, `["iso^"]` in this case. If you can't use the result of a method, the method has the new field `return_usable` with the value `"no"`. If that depends on a type argument or a type alias, the value can be `"depends"`.

With `"cap":"iso"` or `"cap":"trn"`, the answer is for a variable with that capability.

For a union, `callable` could have a method that you can't call, because the members' methods need different capabilities, such as `fun ref` and `fun val`. It isn't there now.

Bare functions, such as `fun @f()`, are in `callable` now. They were in `not_callable`.
