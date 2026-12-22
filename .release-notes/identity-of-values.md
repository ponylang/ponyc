## Fix wrong results of `is` and `isnt` for numbers and tuples

The result of `is` and `isnt` could depend on how a value was stored or typed. These cases were wrong:

* Floats. `0.0 is -0.0` was `true`, and a `NaN` wasn't the same as itself. Two floats are now the same if they have the same type and the same bits, which matches `digestof`. Two floats that were both in a union or an `Any` already worked like that.
* A tuple with an element whose type is a union, a trait or an interface, compared with a tuple in a union or an `Any`. If the element was a number or a tuple, the result could be `false` for tuples with the same values.
* `U128` and `I128` in a union or an `Any`. Two values that differ only in their high 64 bits were the same, and two equal values could be different. On 32-bit Arm, `U64`, `I64` and `F64` had the same problem with their high 32 bits.
* On 64-bit platforms, a number of at most 32 bits that a `match` took, as a union or an `Any`, out of a tuple in a union or an `Any`. It wasn't the same as an equal number in another union or `Any`.
* A number in a union of numbers and tuples, compared with a value in another union, when the unions share no number type but both have a tuple. The result could be `true` for a number and a string.

This program is an example of the second case. It printed `false`, and now it prints `true`:

```pony
actor Main
  new create(env: Env) =>
    let a: (Any val, U8) = (U64(7), 1)
    let b: Any val = (U64(7), U8(1))
    env.out.print((a is b).string())
```

Some library code compares with `is`, so it also gives different results for floats:

* `SetIs` and `MapIs` can now find a `NaN` that you put in, and `dedup` and `unique` of `Iter` now remove repeated `NaN`s.
* `find`, `contains` and `rfind` of `Array`, and `find` and `contains` of the persistent `Vec`, now find a `NaN` with the same bits. They no longer find `0.0` when you look for `-0.0`.
* `assert_is` and `assert_isnt` of PonyTest now treat `0.0` and `-0.0` as different, and a `NaN` as the same as itself.

If you want a search to use `==` for floats, pass a function. Before:

```pony
array.contains(x)
```

After:

```pony
array.contains(x, {(l, r) => l == r })
```
