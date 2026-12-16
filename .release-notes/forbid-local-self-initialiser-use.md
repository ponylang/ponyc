## Reject local assignment and conflicting constructor calls in an initialiser

Previously, the compiler crashed when compiling an assignment to a `var` local variable inside its own initialiser, or compiled the assignment in unreachable code or a constructor receiver. The compiler now rejects assignments to `var` and `let` local variables inside their own initialisers with `can't assign to a local variable inside its own initialiser`.

Previously, the compiler accepted a constructor call on a local variable inside its own initialiser even when a nested scope in that initialiser redeclared the same name (or a name that differs only by case). The compiler now rejects this call so the local name refers to one declaration in the initialiser.

Before this change, you could write:

```pony
let c: C = (if cond then let c: U8 = 1 end; c.create())
```

Use the type name directly instead of the local variable name:

```pony
let c: C = (if cond then let c: U8 = 1 end; C.create())
```

For a local assignment inside its own initialiser, move the assignment out of the initialiser. Before:

```pony
var x: U8 = (x = 1; x + 2)
```

After:

```pony
var x: U8 = 1
x = x + 2
```

Calling a constructor on a local variable (`let x: Array[U8] = x.create()`) stays valid when no nested scope in the initialiser redeclares `x`.
