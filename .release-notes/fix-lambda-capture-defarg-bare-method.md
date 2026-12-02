## Fix crash when capturing parameters or fields in default arguments or bare methods

Previously, `ponyc` crashed when a lambda or object literal captured a method parameter in a default argument (such as `fun f(a: U8 = ({() => a })()) => None`), a field in a default argument of a type defined after the call site, or a field in a bare method.

`ponyc` now reports the corresponding compile error (`can't reference a parameter in a default argument`, `can't reference 'this' in a default argument`, or `can't reference 'this' in a bare method`) instead of crashing.
