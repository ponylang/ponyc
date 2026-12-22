## Fix wrong advice to use `fun ref` when a field can't be written

When you assigned to a field in a `box`, `val` or `tag` function, the compiler told you to use `fun ref`, even if a `ref` function couldn't write to the field either. This program got that advice, but `_config` is a `val`, so nothing can write to its fields:

```pony
class Config
  var retries: U8 = 3

class Client
  var _config: Config val = recover val Config end

  fun box disable_retries() => _config.retries = 0
```

The error is now "left side is immutable", the same as in a `ref` function. If a `ref` function could write to the field but the value isn't safe to write there, the error is only "cannot write to a field in a box function". If a `ref` function could make the write but the method is `_final`, the error says that a `_final` method must be `box`.
