## Use both `apply` and `values` of an interface to infer an array literal's type

An array literal can get its element type from an interface. `ponyc` takes it from the result of `apply`, or from the `Iterator` that `values` returns. If both methods could give one, `ponyc` only used `apply`. With a wider type in `apply` than in `values`, it then found no element type that fit:

```pony
interface Names
  fun apply(i: USize): (String | None) ?
  fun values(): Iterator[String]

actor Main
  new create(env: Env) =>
    let none: Names = []
    let some: Names val = ["Ada"; "Grace"]
```

The first literal failed with "an empty array literal must specify the element type or it must be inferable from context". The second one failed because `ponyc` didn't make the array a `val`. Now `ponyc` uses both methods, and both literals compile.

`ponyc` also found no element type if the parameter of `apply` or the result of `values` was a type alias, such as `type Index is USize`, or if the type of that parameter was a type parameter of the interface that stands for `USize`. Now `ponyc` finds the element type in these cases.

`Names` gives the element type `String` now. So if you use such an interface in a union, an array literal that is meant for another type in the union can need a written element type:

```pony
// Before
let n: U8 = 1
let x: (Names val | Array[U8] val) = []
let y: (Names | Any ref) = [n]

// After
let n: U8 = 1
let x: (Names val | Array[U8] val) = [as U8:]
let y: (Names | Any ref) = [as U8: n]
```

The element type can't come from an interface if it depends on the capability of the receiver of `apply` or `values` in a type argument. `ponyc` didn't always check that. In this example, write the element type too:

```pony
interface Plain[A]
  fun foo()

interface Plains
  fun apply(i: USize): Plain[this->String ref] val ?

// Before
let z: Plains = []

// After
let z: Plains = [as Plain[String ref] val:]
```
