## Fix a compile error when a program declares `pony_asio_event_setnsec` correctly

The `net` and `time` packages declared the runtime function `pony_asio_event_setnsec` with a `U32` result. The function returns nothing. A program that used either package, directly or through another package, and declared the function with the correct `None` result failed to compile with "conflicting calls for FFI function: return values have incompatible types". The two packages now declare it with a `None` result.

A program that has its own declaration of the function with a `U32` result, and uses `net` or `time` directly or through another package, no longer compiles. Change the declaration to `None`:

Before:

```pony
use @pony_asio_event_setnsec[U32](event: AsioEventID, nsec: U64)
```

After:

```pony
use @pony_asio_event_setnsec[None](event: AsioEventID, nsec: U64)
```
