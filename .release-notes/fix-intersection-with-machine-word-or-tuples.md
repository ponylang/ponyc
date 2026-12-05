## Fix code generation for values whose type is an intersection that holds a machine word or tuples

ponyc crashed during code generation when a program used a value whose type is an intersection that holds a machine word, such as `(U32 & Any val)`, where the machine word itself was expected. This happened when the value was assigned to a `U32` local, field, or tuple element, passed as a `U32` argument, returned as a `U32`, or captured as `U32` in a match. It also happened when such a value was sent to a behaviour that takes a machine word or a tuple that holds one, or was used as the right operand of an arithmetic, comparison, shift, or logical operator, such as `y + x`. As an FFI argument, such a value made ponyc crash or, for an `I64` parameter, passed a memory address instead of the number.

```pony
actor Main
  new create(env: Env) =>
    let x: (U32 & Any val) = 7
    let y: U32 = x
    env.out.print(y.string())
```

ponyc also crashed when a value whose type is an intersection of tuples, such as `((U8, String) & (U8, Stringable))`, was assigned to a local.

```pony
primitive P
  fun f(): ((U8, String) & (U8, Stringable)) => (1, "x")

actor Main
  new create(env: Env) =>
    let t = P.f()
```

Both programs now compile and run.

A value whose type is a union or an intersection of tuples also made ponyc fail when it was sent to a behaviour that takes a tuple. ponyc reported "Module verification failed". This now compiles.

```pony
actor Receiver
  be take(t: (U8, Any val)) => None

actor Main
  new create(env: Env) =>
    let t: ((U8, String val) | (U8, Array[U8] val)) = (1, "a")
    Receiver.take(t)
```

A value whose type is an intersection that holds a machine word also gave wrong results with `digestof` and `is`. For `x: (U64 & Any val) = 7`, `digestof x` returned a memory address instead of `7`, and `x is y` returned `false` when `y` was another `(U64 & Any val)` that held `7`. They now give the same results as for the machine word itself.
