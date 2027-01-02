## Reject ephemeral types in unassigned field and local declarations

A field or local variable cannot have a type that can be `iso^` or `trn^`. Previously, `ponyc` rejected those types only when an assignment targeted the field or local. A field on a type with no constructors or an unassigned `var` local in unreachable code compiled without an error:

```pony
class C

class Example
  var x: C iso^
  fun create() => None
```

This is now a compile error (`illegal type for field` or `illegal type for local`). Remove the `^` from the field or local type (or alias an ephemeral type parameter with `!`):

```pony
class C

class Example
  var x: C iso
  fun create() => None
```
