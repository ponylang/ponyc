## Fix a compiler crash for a struct type that a program never makes

`ponyc` could crash on a program with a union of tuples that have structs or `NullablePointer`s in them, if the program never makes one of those types. In this program that's `S5[X iso!]`:

```pony
class X

struct S5[A: Any #any]

class Hold[A: Any #any]
  let u: ((U8, S5[X tag] val) | (U8, S5[A!] tag))

  new create() =>
    u = (U8(1), recover val S5[X tag] end)

actor Main
  let _h1: Hold[X iso] = Hold[X iso]
  let _h2: Hold[X iso^] = Hold[X iso^]

  new create(env: Env) =>
    let s = S5[U8]
```

The program now compiles.
