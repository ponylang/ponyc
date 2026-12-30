## Reject invalid alias intersections in viewpoint-adapted default type arguments

`ponyc` now rejects invalid type alias intersections in viewpoint-adapted default type arguments inside object literals, lambdas, and expression-position type alias references. Previously, `ponyc` accepted those invalid intersections.
