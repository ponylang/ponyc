## Restrict capabilities of destructive reads of `ref` and `trn` fields through `iso` and `trn` receivers

Previously, destructively reading a `ref` or `trn` field through a non-ephemeral `iso` or `trn` receiver (either from the result of a field assignment such as `let old = (p.a = new_val)` or via `consume p.a`) produced an ephemeral `iso^` or `trn^` reference even when another field of the same receiver still aliased that value. Converting the enclosing receiver to `val` then left both a `val` reference and a mutable `iso` or `trn` reference pointing to the same object, breaking reference capability safety.

For destructive field reads through non-ephemeral `iso` and `trn` receivers, reading a `trn` field now yields `val` (for both `iso` and `trn` receivers), and reading a `ref` field now yields `tag` (for `iso`) or `box` (for `trn`). Concrete `iso`, `val`, `box`, and `tag` fields, generic `#send` and `#share` fields, and destructive reads through `ref` receivers or ephemeral `iso^` and `trn^` receivers yield the same capabilities as before.

Inside generic code, `#read` fields yield `tag` through `iso` and `box` through `trn`, while `#alias` and `#any` fields adapt to `tag` through both `iso` and `trn` (preserving `val` when matched or narrowed to `val`, and `box` through `trn` when narrowed to `ref`, `trn`, or `box`). Concrete instantiations such as `Box[String iso] iso` still have concrete `iso` fields and yield `iso^`. Viewpoint-adapted (`->`) generic fields keep their capability when every possible capability is `val` or `tag`, map `trn` to `val` when every possible capability is `trn`, `val`, or `tag`, and yield an ephemeral capability when every possible capability is `iso`, `val`, or `tag` (with at least one `iso`), every left side is a single non-ephemeral origin, and the right side is `iso` or `#send`; other viewpoint-adapted generic fields adapt through `iso->(box->T)` (for `iso`) or `box->T` (for `trn`) so they never yield mutable capabilities.

Before:

```pony
class Pair
  var a: String ref
  var b: String ref
  new create() =>
    let s = String .> append("hello")
    a = s
    b = s

actor Main
  new create(env: Env) =>
    let p: Pair iso = recover iso Pair end
    // Previously compiled even though p.b still aliased s; now rejected:
    let old: String iso = (p.a = recover iso String end)
```

After:

```pony
actor Main
  new create(env: Env) =>
    let p: Pair iso = recover iso Pair end

    // Accept the adapted capability (tag for ref fields of an iso receiver):
    let old_tag: String tag = (p.a = recover iso String end)

    // Or consume the receiver first so no alias to p.b remains, yielding iso^:
    let old_iso: String iso = ((consume p).a = recover iso String end)
```
