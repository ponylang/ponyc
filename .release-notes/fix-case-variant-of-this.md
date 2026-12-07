## Reject a name that differs from `this` only by case

A local, field, parameter, method or package alias whose name differed from `this` only by case, such as `tHis`, could crash the compiler when the same code used `this`:

```pony
actor Main
  new create(env: Env) =>
    let tHis: U8 = 0
    this.foo()
  fun foo() => None
```

Pony already rejects two names that differ only by case. A name like `tHis` now gets the same treatment against `this`: it fails to compile with "can't use the name 'tHis', which differs from 'this' only by case". Rename it to fix code that hits this.
