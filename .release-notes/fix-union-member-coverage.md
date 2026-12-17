## Fix capability errors on union patterns where one member covers another

A `match` capture or an `as` target with a union type was rejected with "this capture violates capabilities" when one member of the union needed a capability that the matched value didn't have. This happened even when another member of the union, which the matched value's capability allows, matched every value of the matched type that the first member could match. Now the compiler accepts these patterns.

```pony
trait T1
trait T2
class C is (T1 & T2)

primitive Example
  fun same_class(s: String ref) =>
    match s
    | let x: (String ref | String val) => None
    end

  fun trait_member(c: C ref) =>
    match c
    | let x: (T1 box | T2 val) => None
    end
```

This also works when the matched value's type is a union, or a tuple with union elements, and doesn't involve a type parameter: with `v: (C ref | U8)`, `v as (T1 box | T2 val)` compiles, because every `C` is a `T1`, so `T1 box` matches every `C ref` value that `T2 val` could match, and a `U8` matches neither. The same applies to unions inside tuple patterns. Code that matches on such a binding later is still checked against every member of the union, so it can't get a capability that the original value didn't allow.

## Fix compiler crash when a matched class's type argument is a recursive type alias

Matching a value against a pattern of the same generic class could crash the compiler when a type argument was a recursive type alias with no type parameter in it. For example, matching a `Cons[L] ref` against `let x: Cons[None] ref`, where `type L is (None | Cons[L] ref)`, crashed instead of reporting that the pattern can never match. Now the compiler reports the error.
