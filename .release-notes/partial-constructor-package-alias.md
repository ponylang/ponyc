## Fix partial application of type alias constructors through package aliases

Previously, partially applying a constructor on a type alias imported through a package alias failed to compile with `cannot capture`:

```pony
// lib/lib.pony
class Ng
  new create(x: U8) => None

type NgA is Ng

// main/main.pony
use l = "../lib"

actor Main
  new create(env: Env) =>
    let f = l.NgA~create(1)
```

These partial applications now compile and run.
