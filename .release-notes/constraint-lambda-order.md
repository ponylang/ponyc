## Fix rejection of literals with several lambda types in a constraint

The compiler rejected a lambda, or an object literal with a generic method, if the constraints of the type parameters had more than one lambda type. The first error message named a type that only the compiler uses:

```pony
actor Main
  new create(env: Env) =>
    let f = {[A: ({(A): U8} | {(A): U16})](a: A) => None}
```

```
Error:
main.pony:3:19: can't find definition of '$1$1'
```

These literals now compile.

In the type parameters of types and their methods, such constraints did compile, but each additional lambda type could double the time that the compiler spent on the constraint. A constraint with ten of them could take several seconds. Now it takes about as long as the same constraint with named interfaces.
