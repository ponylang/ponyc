## Fix C code calling the wrong method of a `\c_api\` type

C code calls a method of a `\c_api\` type by the name of the type, an underscore and the name of the method. If that was also a name that `ponyc` used internally for another method of the type, C called the other method:

```pony
primitive \c_api\ Math
  fun val add(x: I64, y: I64): I64 => x + y
  fun val val_add_www(x: I64, y: I64): I64 => x * y
```

Here `Math_val_add_www(6, 7)` in C called `add` instead of `val_add_www`, and with the wrong arguments, so the result was a garbage number. There was no error or warning. C now calls `val_add_www`.

The internal names of the methods of `\c_api\` types look different because of this. There's now a `$` after the name of the type, so `Math_val_add_www` is `Math$val_add_www`. You can see these names in a debugger, for example. The names that C code uses are the same as before.
