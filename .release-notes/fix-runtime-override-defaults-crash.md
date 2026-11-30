## Fix compiler crash on an operator in `runtime_override_defaults`

The compiler crashed with a segmentation fault when the `runtime_override_defaults` method of the `Main` actor used an operator on a number, such as `==`, `<`, or `+`. A call to a recursive primitive function, or to a method such as `min` that uses an operator, crashed it the same way. For example, the compiler crashed on this program:

```pony
actor Main
  new create(env: Env) => None

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponynoyield = U32(1) == 1
```

The program now compiles.
