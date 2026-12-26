## Find the definition of members on more kinds of receivers in `pony-lsp`

Go to definition, hover, find references and the other features of `pony-lsp` that need the definition of a method or a field did nothing for some receivers:

```pony
type Names is Array[String]

class Example
  var _items: Array[String] = Array[String]

  fun field(): USize =>
    _items.size() // a `ref` field in a `box` method

  fun through_alias(ns: Names): USize =>
    ns.size() // a type alias

  fun type_parameter[A: Stringable box](a: A): String =>
    a.string() // a type parameter

  fun ref chain() =>
    this.>field() // a chain on `this`
```

They work for all of these now. For an intersection, they also work if only some of its members have the method. The same goes for the queries of `pony-agent-server` that show a definition.

A rename of a method now also changes its partial applications, such as `one~add`. Before, they kept the old name.

A call on a union can run a method of each member. If you rename one of these methods, `pony-lsp` now renames all of them. Before, it only renamed one, and the program didn't compile any more.
