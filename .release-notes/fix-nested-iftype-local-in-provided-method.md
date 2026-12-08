## Fix a crash compiling a local used in a nested `iftype` in a trait's default method

ponyc could crash while generating code for a type that provides a trait. The crash came from a local declared before two nested `iftype`s in one of the trait's default methods and used inside the inner `then` branch, or from an element of a tuple parameter used there. For example, this code crashed ponyc, where the trait's two type parameters get the same type argument:

```pony
trait val Bar
trait val Qux

class val Baz is (Bar & Qux)
  new val create() => None

trait Doer[A: Any val, B: Any val]
  fun b(): B
  fun go(): String =>
    let bb = b()
    iftype A <: Bar val then
      iftype B <: Qux val then
        let pair = (bb, U8(1))
        pair._2.string()
      else
        "no"
      end
    else
      "no"
    end

class D[T: Any val] is Doer[T, T]
  let _t: T
  new create(t: T) => _t = t
  fun b(): T => _t
```

`D[Baz](Baz).go()` now compiles and returns `"1"`. A `match` capture of the narrowed type parameter there, such as `| let q: B =>`, crashed ponyc the same way. A `match` there on a parameter of type `B` could also compile to a program that crashed, for example with a `U8` argument and a `(U8 | Named)` type argument, where `Named` is a class. Both now compile and match correctly.
