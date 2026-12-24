## Fix C headers for `\c_api\` methods with parameter names that C can't use

The C header that `ponyc` writes for a `\c_api\` type had the names of the Pony parameters in it. Some names that are fine in Pony mean something else in C, and then the header didn't compile. That could be a C keyword like `int`, a type like `size_t`, a macro like `linux`, or `pony_this`, which is what the header called the receiver.

```pony
class \c_api\ Buffer
  fun fill(int: I64, size_t: USize) => None
```

The names are in comments now, so you can use any name that Pony allows:

```c
extern void Buffer_fill(void* /* this */, int64_t /* int */, size_t /* size_t */);
```
