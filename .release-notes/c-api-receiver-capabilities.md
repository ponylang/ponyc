## Stop exporting `\c_api\` methods that Pony can't call, and fix `this` in C calls to primitives

When C code called a `fun box` method of a `\c_api\` primitive, `this` was `box` in the method. When Pony code calls the method on the primitive itself, `this` is `val`. If the method used `this->`, the two calls could give different results:

```pony
primitive \c_api\ Example
  fun box check(): U8 => _is_val[this->String ref]()

  fun _is_val[A: String #read](): U8 =>
    iftype A <: String val then 1 else 2 end
```

`Example.check()` returned 1 in Pony, but `Example_check()` returned 2 in C. Now `this` is `val` in the C call too, and both return 1.

If a `fun box` method of a `\c_api\` primitive has specializations with `this->` in an `iftype` guard, C code now gets the specialization for `val`. If its signature is different from the one that C code got before, the function in the generated header is different too. A method that wasn't exported, because the old specialization was partial or had a tuple in its signature, can now be exported. One that was exported can now be missing, for the same reasons.

The types of a function in the header could also differ from the ones in the program, and C code then got a wrong value. This could happen if the program also used the exported type with type arguments that only differed in a `^`, such as `String iso^` instead of `String iso`, and the guard selected a different specialization for that. `ponyc` now reports an error when the types differ.

`ponyc` also exported methods with a receiver capability that a primitive or an actor never has in Pony code, unless the reference to it comes from an FFI call. It no longer exports the `fun iso`, `fun trn` and `fun ref` methods of a primitive, or the `fun iso`, `fun trn` and `fun val` methods of an actor. If a type has no other methods that C can call, `ponyc` now reports that it has no exportable methods.

If your C code calls one of these methods, change its capability. Use `fun box`, unless the method changes the fields of an actor. Then it has to be `fun ref`. If the body of an actor's `fun val` needs `this` or a field to be `val`, you have to change the body too.

Before:

```pony
actor \c_api\ Counter
  fun val limit(): U64 => 10
```

After:

```pony
actor \c_api\ Counter
  fun box limit(): U64 => 10
```
