## Reject `\c_api\` methods with a 128-bit integer where C has no matching type

You could export a method that takes or returns an `I128` or a `U128` to C on any platform. On x86-64 Windows, C and Pony pass these numbers in different ways, so the C code compiled but got wrong values. On 32-bit platforms, C has no 128-bit integers, so the header didn't compile. On arm64 Windows, Microsoft's C compiler doesn't have them either.

`ponyc` now reports an error for a `\c_api\` type on Windows and on 32-bit platforms if one of the methods that it exports takes or returns an `I128` or a `U128`. It's an error even if your C code never calls the method, or if the type is in a package that you only use. Nothing changes on other platforms.

Export a class that has only the methods you need instead.

Before:

```pony
use "buffered"

type \c_api\ Buffer is Writer
```

After:

```pony
use "buffered"

class \c_api\ Buffer
  embed _writer: Writer = Writer

  fun ref u32_le(data: U32) => _writer.u32_le(data)
```

Pony code that passed a `Writer` to C has to pass a `Buffer` now. The object is a `void*` in C, so you don't get an error if you pass the wrong one.

To pass a 128-bit integer on these platforms, use two `U64`s.
