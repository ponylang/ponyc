## Fix non-capturing lambda identity with type aliases that discard `this->`

Previously, when a lambda's inferred type or a captured value's type used a type alias that discarded or simplified away a `this->` type argument (such as `type AlwaysVal[X] is String val` in `{(): AlwaysVal[this->String ref]} val`), `ponyc` still treated the lambda as depending on the enclosing receiver capability. For non-capturing lambdas, calling the enclosing `box` method on `ref` and `val` receivers produced lambdas that were not `is`-identical.

`ponyc` no longer ties a lambda to the enclosing receiver capability when a non-recursive type alias discards or simplifies away its `this->` type arguments, preserving singleton `is` identity for non-capturing lambdas across receiver capabilities.
