## Add an `AST` method for the `^` and `!` on a whole viewpoint type

`AST` in the `pony_compiler` library has a new `fun box` method, `viewpoint_modifiers(): Array[String] val`. It returns the modifiers that apply to a viewpoint type as a whole, in the order they apply. A modifier is `^`, `!`, or the word `unaliased`, which does the opposite of `!`. You can't write a modifier on a whole viewpoint in Pony source, but an inherited method can have one in its types. Here, the type of `x` in `Holder.alias` is `(A->B)!`, and `viewpoint_modifiers()` returns `["!"]` for it:

```pony
trait Viewer[V: Any #any]
  fun alias(x: V!) => None

class Holder[A: Any trn, B: Any trn] is Viewer[A->B]
```

A tool that builds the text of a type from its nodes can add them like this:

```pony
use "pony_compiler"

primitive WithModifiers
  fun apply(viewpoint: AST box, text: String): String =>
    var result = text
    for modifier in viewpoint.viewpoint_modifiers().values() do
      let space = if modifier == "unaliased" then " " else "" end
      result = "(" + result + ")" + space + modifier
    end
    result
```
