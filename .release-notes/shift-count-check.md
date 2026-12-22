## Check constant shift counts the same way on every platform

ponyc rejects a shift by an integer literal that isn't less than the number of bits in the type. It did that only for the platform that you compiled for. This compiled on a 64-bit platform and failed on a 32-bit one:

```pony
let a: USize = USize(1) << 40
```

It's now an error on every platform, because `USize` and `ISize` can have 32 bits. `ULong` and `ILong` have 32 bits on 64-bit Windows too. If you need 64 bits everywhere, use `U64` or `I64`. For example, code that puts a number together from bytes can do that in `U64` and convert it at the end.

Before:

```pony
fun length(a: U8, b: U8): USize =>
  (a.usize() << 32) or (b.usize() << 24)
```

After:

```pony
fun length(a: U8, b: U8): USize =>
  ((a.u64() << 32) or (b.u64() << 24)).usize()
```

If the code is only for platforms where the type has 64 bits, put it in an `ifdef` that says so: `ifdef not ilp32` for `USize` and `ISize`, or `ifdef lp64` for any of the four types. Only the flags `ilp32`, `llp64` and `lp64` count for this. A shift in `ifdef windows` or `ifdef native128` is still an error.

ponyc now also checks shifts of types with a fixed width, such as `U32(1) << 40`, in code that it didn't check before: code for other platforms in an `ifdef`, code that the program doesn't use, and calls with `.>`.
