## Fix union type inference for lambdas with a written capability and viewpoints

When a lambda literal has a written capability and an expected union type contains a viewpoint-adapted callable type such as `this->{(U8): U8} ref`, `ponyc` now compares the lambda's capability against each candidate's viewpoint-adapted capability instead of its unadapted capability. For example, in a `fun box` method, `ponyc` now infers `{(U16): U16} ref` for `let l: (this->{(U8): U8} ref | {(U16): U16} ref) = {(x) => x} ref` because `ref` cannot satisfy `this->ref`.

Capture-free lambdas with a written `box` or `tag` capability compile to anonymous primitives with `val` capability, so `ponyc` compares them as `val`. For a union such as `({(U8): U8} box | {(U16): U16} val)`, `ponyc` previously ruled out the `val` candidate for a capture-free `box` or `tag` lambda; `ponyc` now reports an ambiguity error when the matching candidates specify different omitted parameter or return types. Write the omitted parameter or return types explicitly on the lambda to disambiguate.

Before:

```pony
primitive P
  fun f() =>
    let l: ({(U8): U8} box | {(U16): U16} val) = {(x) => x} box
```

After:

```pony
primitive P
  fun f() =>
    let l: ({(U8): U8} box | {(U16): U16} val) = {(x: U8): U8 => x} box
```
