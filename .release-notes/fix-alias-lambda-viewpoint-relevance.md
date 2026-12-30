## Fix false complexity errors for recursive type aliases with lambda types and viewpoints

Previously, `ponyc` rejected some valid recursive type aliases containing a lambda type and a viewpoint with `"type alias expansion is too complex to check its intersection types"`, even when no intersection type was affected by the growing type parameter.

`ponyc` now accepts these recursive type aliases when a growing type argument does not expose an intersection type to a viewpoint (for example, when an intersection type is already inside a nominal type such as `Array[(I1 val & I2 val)]`, or when the growing parameter is unrelated to any intersection).
