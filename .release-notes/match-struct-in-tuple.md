## Fix `match` and `as` mixing up structs in tuples

If a union had tuples with different structs of the same generic type, `match` and `as` treated them as the same type. This program took a `Box[U64]` for a `Box[String]` and crashed:

```pony
struct val Box[A: Any val]
  let v: A
  new val create(v': A) => v = v'

actor Main
  new create(env: Env) =>
    let x: ((Box[U64] val, U8) | (Box[String] val, U8)) = (Box[U64](7), 1)
    match x
    | (let s: Box[String] val, _) => env.out.print("string " + s.v)
    | (let u: Box[U64] val, _) => env.out.print("u64 " + u.v.string())
    end
```

It prints `u64 7` now.

## Fix `match` and `as` rejecting different structs in tuples

You couldn't tell different structs apart when they were in the tuples of a union. The compiler rejected programs such as this one with "since a struct lacks a type descriptor". They compile now:

```pony
struct S1
  let a: U8 = 1

struct S2
  let b: U8 = 2

actor Main
  new create(env: Env) =>
    let x: ((S1, U8) | (S2, U8)) = (S1, 1)
    match x
    | (let s: S1, _) => env.out.print("S1: " + s.a.string())
    | (let s: S2, _) => env.out.print("S2: " + s.b.string())
    end
```

In generic code, you can also match a struct whose type arguments have a type parameter in them, on its own or in a tuple. The type argument decides which case matches:

```pony
primitive Name
  fun apply[A](p: Pointer[A] tag): String =>
    match p
    | let _: Pointer[U8] tag => "bytes"
    else
      "something else"
    end
```
