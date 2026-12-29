## Fix 'this->' viewpoints in lambdas inside non-box methods and field initialisers

Writing a `this->` viewpoint inside a `box` lambda literal failed to compile when the lambda appeared inside a non-`box` method (such as `fun ref`, `fun val`, `new`, or `be`) or inside a field initialiser, even though the `this->` belongs to the lambda's own `box` `apply` method.

`ponyc` now checks `this->` viewpoints in regular lambdas against the lambda's own receiver capability rather than the enclosing method:

```pony
interface Measure
  fun box apply(a: this->String ref): USize

class Example
  let measure: Measure box =
    {(a: this->String ref): USize => a.size() }

  fun ref run(): USize =>
    let g = {(x: this->String ref): USize => x.size() }
    g("hello") + measure("abc")
```

`ponyc` also rejects `this->` viewpoints written in a lambda whose omitted receiver capability is inferred as non-`box`.
