## Fix consumed-field parent check allowing iso duplication and falsely rejecting unrelated fields

When a program consumes and reassigns a nested `var` field such as `inner.c`, the compiler previously allowed code to mutate or consume a parent object before reassigning `inner.c`. Code compiled when it reassigned or destructively read a parent field or local variable (such as `inner = repl`), consumed a parent through an alias, parameter, intermediate owner, local binding, or `this`, or mutated a parent in an earlier element of a tuple assignment. Because an assignment evaluates the right-hand side before the left-hand side, replacing `inner` with `repl` wrote the new value into `repl` and left the original `inner` holding a duplicate `iso` reference. Code also compiled without reassigning a consumed field when it consumed a field on the left-hand side of an assignment or assigned to a different field with the same name. When a field consume appeared inside an array literal, explicit lambda capture, or partial application, code could read the consumed field or mutate or consume a parent before reassignment. In addition, when an assignment combined a consumed field, a consumed local variable, and a partial call, the compiler skipped the partial-call error. The compiler now rejects all of these invalid programs.

Several valid programs also previously failed to compile or crashed the compiler. Consuming an unrelated field whose name is a prefix of a consumed nested field's name (such as consuming `a` while `ab.c` is consumed) failed to compile. Nesting an assignment that consumes and reassigns a field inside the right-hand side of another such assignment could also fail to compile. Consuming an unrelated local variable in the same assignment or consuming a field through a tuple element (such as `pair._1.c`) could crash the compiler. All of these valid programs now compile.

The compiler also conservatively rejects reassigning or consuming a parent field with the same name on another instance of the same type (including a different generic instantiation, such as `Box[U32]` while consuming a field on `Box[U8]`) in the same assignment or in a called function. It rejects mutating or consuming a parent before the field is consumed or in another branch of the same assignment. If existing code fails with these errors, move the parent mutation or consume outside the assignment that consumes the field:

Before:

```pony
inner.c = (inner = repl; transform(consume inner.c))
```

After:

```pony
inner = repl
inner.c = transform(consume inner.c)
```
