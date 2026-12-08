## Align object literal field initialiser and lambda capture scoping with classes

Field initialisers in object literals and capture values in lambdas now follow the same scoping rules as field initialisers in classes.

Each field initialiser in an object literal, and each capture value in a lambda, can now read earlier fields or captures declared in the same literal. Earlier `var` fields and earlier captures can be reassigned in later initialisers or capture values, without affecting same-named variables in the enclosing scope.

```pony
// Earlier fields and captures are now in scope for later ones.
let o = object
  let a: U32 = 10
  let b: U32 = a + 5
  fun get(): U32 => a + b
end

let f = {()(a: U32 = 10, b: U32 = a + 5): U32 => a + b}
```

A local variable declared inside a field initialiser or capture value is now isolated from the enclosing method and type, so it can shadow names from the enclosing scope without causing a reuse error.

A local variable declared inside a field initialiser or capture value can no longer share a name (ignoring case) with any member of the literal itself. Members include declared fields, explicit or implicit captures, declared or inherited methods, the default `create` constructor, and a lambda's `apply` (or custom method name). When a literal becomes a primitive (no declared fields other than `_`, no explicit or implicit captures other than `_`, no behaviours, and no `ref`, `iso`, or `trn` capability), its members also include `eq` and `ne`.

Because earlier fields and captures now shadow same-named outer variables in later field initialisers and capture values, a later field initialiser or capture value that reads or reassigns a shadowed name now refers to the earlier field or capture instead of the outer variable. Existing code that relied on the outer variable can now fail to compile (for example, consuming an earlier field or capture) or silently read or mutate the earlier field or capture instead. Taking `addressof` an earlier `var` field or capture is also rejected (unlike class field initialisers) because the anonymous object is not allocated until all initialisers finish. Use a distinct name when a later initialiser or capture value needs to refer to an outer variable, or use `this.<field>` to refer to a shadowed field of the enclosing type.

```pony
// Before: `consume x` consumed the outer `x` and left capture `x` intact.
// Now: `consume x` refers to the earlier capture `x` and fails to compile.
let x: C ref = C
let f = {()(x, y: C ref = consume x) => None}

// After: give the earlier capture a different name.
let x: C ref = C
let f = {()(saved: C ref = x, y: C ref = consume x) => None}

// Before: `y` read the outer `n` (1).
// Now: `y` reads the earlier field `n` (2).
let n: U8 = 1
let o = object
  let n: U8 = 2
  let y: U8 = n
end

// After: give the outer variable or field a distinct name (or use `this.<field>` for an enclosing field).
let outer_n: U8 = 1
let o = object
  let n: U8 = 2
  let y: U8 = outer_n
end
```

Rename any local variable declared inside a field initialiser or capture value that shares a name (ignoring case) with a member of the literal.

```pony
// Before: compiled. Now: can't reuse name 'foo'.
let o = object
  let a: U8 = (let foo: U8 = 1; foo)
  fun foo(): U8 => a
end

// After: rename the local inside the initialiser.
let o = object
  let a: U8 = (let tmp: U8 = 1; tmp)
  fun foo(): U8 => a
end
```
