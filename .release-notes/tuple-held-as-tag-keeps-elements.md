## Fix use of freed memory in tuples held as `tag`

A tuple held only through a `tag` reference, such as an `Any tag`, didn't keep its elements alive. When an element was itself a boxed value, like the `U64` in a `((U64 | None), U8)`, the garbage collector could free it while the tuple still referred to it. Comparing the tuple with `is` or taking its `digestof` then read freed memory, giving wrong results or a crash. For example, a tuple sent like this, where `keep` takes an `Any tag`:

```pony
let inner: (U64 | None) = U64(0x1122334455667788)
let as_tag: Any tag = (inner, U8(3))
receiver.keep(as_tag)
```

Holding a tuple through `tag` now keeps its elements alive for as long as the tuple is alive. An actor inside such a tuple is kept alive too, so its finaliser can run later than before.
