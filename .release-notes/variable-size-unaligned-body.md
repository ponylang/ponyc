## Fix `VariableSize` rejecting some data that isn't aligned to bytes

With `VariableSize` in `binary_codec`, `decode` could return `MalformedData` for correct data if the body didn't start at a byte boundary. That happened with `Many` in the body if its elements are smaller than a byte, for example `Many[U8](BitsU8(4))`. `Many` also read the bits after the body that are in the same byte.
