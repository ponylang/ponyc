## Reject `?` on a call to a behaviour or actor constructor

A behaviour or an actor constructor can't be partial, because the caller doesn't wait for it to finish. The compiler still accepted `?` on calls to them:

```pony
actor A
  be f() => None

actor Main
  new create(env: Env) =>
    let a = A.create()?
    a.f()?
```

These calls now fail to compile with "call is partial but the method is not - this question mark should be removed", the same error a call to a function that can't raise an error gets. To fix code that hits this, remove the `?`.
