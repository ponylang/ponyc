## Fix `F64.i128()` and `F64.u128()` for NaN on 32-bit and Windows targets

On 32-bit targets and on Windows, converting a NaN to `I128` or `U128` with `F64.i128()`, `F64.u128()` or their `F32` counterparts could return a non-zero value, such as `I128.min_value()`, depending on the NaN's bits. These conversions now return 0 for every NaN, as they already did on other targets.
