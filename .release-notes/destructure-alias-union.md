## Fix destructuring a union of tuples that goes through a type alias

Destructuring assignment rejected a union of tuples when one member was a type alias for another union of tuples. With `type Inner is ((U8, U8) | (U16, U16))`, `(let a, let b) = x` with `x: (Inner | (I32, I32))` was rejected with "can't destructure a union using assignment", and the same union at a nested position crashed `ponyc`. Both now compile and destructure the value, the same as when the alias's union is written in its place.

A tuple pattern nested inside another, such as `(let a, (let b, let c)) = x`, also crashed `ponyc` when the inner position held an intersection of tuples. It's now rejected with "can't destructure an intersection using assignment", as at the top level. A union of tuples with an intersection member is now reported as an intersection too, where it was reported as a union.
