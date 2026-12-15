## Fix wrong results from `%%` and `%%~` on signed integers

`%%` (`mod`) and `%%~` (`mod_unsafe`) on signed integers could give a wrong result when the dividend and the divisor had opposite signs and the divisor was large in magnitude. The result of the operation fits in the type, but an intermediate multiplication overflowed. `modc` and `mod_partial` use the same computation.

```pony
actor Main
  new create(env: Env) =>
    let x: I8 = 127
    let y: I8 = -100
    env.out.print((x %% y).string())
```

In a release build this printed `183`, which isn't an `I8` value. It now prints `-73`.

`%%~` is still undefined for a divisor of zero, and for the minimum value divided by `-1`, where the division overflows.
