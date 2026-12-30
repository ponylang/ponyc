## Lift object literals that inherit a behaviour to anonymous actors

Previously, `ponyc` lifted an object literal to an anonymous `actor` only when the literal declared a `be` directly. An object literal that provided a trait or interface with a behaviour (such as `object is WithBehaviour end`) was treated as a `primitive` or `class` and rejected with `"cannot add a behaviour (...) to a primitive"` or `"cannot add a behaviour (...) to a class"`.

`ponyc` now lifts an object literal to an anonymous `actor` (`tag`) whenever the literal declares or inherits an unguarded behaviour, including through transitive traits, type aliases, intersections, and cross-package traits. An object literal stays a `primitive` or `class` if it locally overrides every inherited behaviour with a `fun tag`.
