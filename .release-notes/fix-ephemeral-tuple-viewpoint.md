## Fix soundness bug in ephemeral tuple viewpoint adaptation

Previously, the compiler distributed an ephemeral `iso^` or `trn^` origin (and generic ephemeral origins `T^` that could instantiate to `iso^` or `trn^`) independently across each element of a tuple. When a tuple contained two or more potentially non-sendable elements (such as `(String ref, String ref)` or `(String ref, String box)`), reading the tuple through a consumed `iso` or `trn` receiver could produce a `val` alias alongside a mutable `ref` (or duplicate `iso` aliases) to the same object. The same unsound aliasing occurred when an intersection or a generic type parameter could instantiate to such a tuple.

Now, when an ephemeral `iso^` or `trn^` viewpoint (or a generic `#send^` or `#any^` viewpoint at its `iso^` or `trn^` instantiations) adapts a tuple with two or more simultaneous potentially non-sendable elements (including across nested tuples), sendable elements keep normal ephemeral adaptation while potentially non-sendable elements adapt through `val->`. Projecting a potentially non-sendable element from such a tuple (such as `((consume holder).pair)._1`) now adapts that element through `val->` instead of adapting it through `iso^->` or `trn^->`.

An ephemeral `iso^`, `trn^`, `#send^`, or `#any^` viewpoint also adapts every member of an intersection uniformly through `val->` so the members remain compatible in two cases: when the intersection itself can hold two or more simultaneous potentially non-sendable elements, or when an intersection with at least one potentially non-sendable member sits inside a tuple that can hold two or more simultaneous potentially non-sendable elements. When that viewpoint adapts a potentially non-sendable type parameter whose constraint allows tuple instantiations, the compiler adapts the type parameter through `val->`. Tuples with zero or one potentially non-sendable element, and non-ephemeral `iso->` and `trn->` viewpoints, are unchanged.

If existing generic code constrains a type parameter `A` to `Any` or an empty interface with a non-sendable capability (such as `Any #any` or `Any ref`) and uses an ephemeral `iso^` or `trn^` viewpoint over `A` where an `iso^` or `trn^` capability is required, constrain `A` to a non-tuple trait or interface, or accept `val->A`:

Before:

```pony
fun extract[A: Any ref](holder: Holder[A] iso): Any iso^ =>
  (consume holder).value
```

After:

```pony
trait NonTuple
  fun tag marker()

fun extract[A: NonTuple ref](holder: Holder[A] iso): Any iso^ =>
  (consume holder).value
```
