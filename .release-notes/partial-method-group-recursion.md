## Fix a partial method being rejected when it calls another method of its own method group

A partial method has to be able to raise an error, and a call back to the method itself doesn't count. The compiler treated every call to a method group as a call to the group's default method. So a default method that called one of its own `iftype` specializations was rejected, though the specialization raises an error:

```pony
primitive P
  fun f[T: Any val](): U8 ? => f[U8]()?
  fun f[T: Any val](): U8 iftype T <: U8 ? => error
```

```text
function signature is marked as partial but the function body cannot raise an error
only source of partiality is a recursive call to this method
```

A call to a method group now counts as a call to the method itself only when the call can run no other method of the group. The program above compiles.

The compiler now also rejects the program below. The specialization's only source of errors is a call that runs that same specialization, so it can never raise an error. That program compiled before. Give the method another source of errors, or remove the `?`:

```pony
primitive P
  fun f[T: Any val](): U8 ? => error
  fun f[T: Any val](): U8 iftype T <: U8 ? => f[U8]()?
```
