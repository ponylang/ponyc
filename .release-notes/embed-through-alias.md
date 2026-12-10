## Fix `embed` fields whose type is a type alias

An `embed` field whose type was a type alias didn't get the same checks and finalisation as a field that names the type directly. A field that embedded its own class through an alias wasn't rejected as recursive, and the compiler crashed. A field whose alias gives a `tag` type, such as `type TagC is C tag`, wasn't rejected as `tag`. An embedded object's `_final` never ran when the enclosing class or actor had no `_final` of its own. All three now behave the same as without the alias:

```pony
type SelfAlias is Node

class Node
  embed next: SelfAlias = Node  // error: embedded fields can't be recursive
  new create() => None
```
