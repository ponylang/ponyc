## Fix a `.>` chain on a field allowing a `val` to be changed

A `.>` call gives back its receiver. If the receiver was a field with an `iso` or `trn` type, the call always gave it back with the type of the field. The method could use one of its arguments to move the object out of the field and into a `val` while it ran. The program then had a `val` and a mutable reference to the same object:

```pony
class X
  var n: U64 = 0
  fun tag steal(m: Main ref) => m.steal()

actor Main
  var _a: X iso = recover iso X end
  var _v: (X val | None) = None

  fun ref steal() => _v = (_a = recover iso X end)

  new create(env: Env) =>
    // Changes the object that is now in _v.
    _a.>steal(this).n = 5
```

A `.>` call on such a field now gives an alias of the field (a `tag` for an `iso`, a `box` for a `trn`) if you pass it an argument that isn't safe to write into the receiver. The example above is now an error. For an `iso` field, the safe arguments are the sendable ones: `iso`, `val` and `tag`. For a `trn` field, a new or consumed `trn` is safe too. The same rule applies when the receiver is another expression that gives an `iso` or a `trn` without `^`, such as an element of a tuple.

Most chains don't change. A chain with only safe arguments, such as `_buf.>append("a").>append("b")`, still gives the type of the field. A chain on a local variable, a parameter or `this` keeps its type whatever you pass to it. Nothing changes for a chain on a new or consumed object.

The compiler goes by the types of the arguments, not by what the method does with them. So this also rejects some chains that don't move the object. If you get an error for one of those, use separate statements:

```pony
// Before
_a.>update(this).n = 5

// After
_a.update(this)
_a.n = 5
```
