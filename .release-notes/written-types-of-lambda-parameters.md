## Fix the written type of a lambda's `_` parameter being ignored

If a parameter of a lambda was named `_`, `ponyc` replaced the type that you wrote with the one that it expected. A wrong type compiled:

```pony
primitive P
  fun f() =>
    let l: {(U8): U8} val = {(_: String): U8 => 1}
```

This is an error now: "right side must be a subtype of left side". Write a type that fits, or leave out the type:

```pony
primitive P
  fun f() =>
    let l: {(U8): U8} val = {(_: U8): U8 => 1}
    let m: {(U8): U8} val = {(_): U8 => 1}
```

An extra `_` parameter with a default value was an error, and it works now:

```pony
primitive P
  fun f() =>
    let l: {(U8): U8} val = {(x, _: U8 = 1) => x}
```
