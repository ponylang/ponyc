## Fix compiler crash when a function returns a parameter whose type can't be consumed

The compiler crashed with an assertion failure, instead of reporting an error, when a function returned one of its parameters and that parameter's type can't be consumed. An intersection of incompatible capabilities is one such type, and an ephemeral `iso^` type is another:

```pony
trait Other
trait M

primitive P
  fun g(x: (Other val & M ref)): M ref => x
  fun h(x: String iso^): String iso^ => x
```

The compiler now reports "illegal type for parameter" for these parameters.

The same crash happened in two other cases, and both now get an error too: returning a match capture of such a type with `return`, and returning a parameter whose type an `iftype` narrows to such a type.
