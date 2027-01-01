## Fix a field of a consumed object that couldn't be read as its type in an `iftype`

If an `iftype` checks a type parameter against a union, `ponyc` could reject a field that you read from a consumed `iso` or `trn` object. This function gave you the error "function body isn't the result type":

```pony
trait Animal
  fun tag name(): String

class Cage[A]
  var item: A
  new create(a: A) => item = consume a

primitive Open
  fun apply[A: Any #read](cage: Cage[A] iso): (A | None) =>
    iftype A <: (Any val | Animal ref) then
      (consume cage).item
    else
      None
    end
```

A `ref` field that you read from a consumed `iso` is an `iso`, because nothing else can use it. A tuple with two or more such parts is the exception: two of them can refer to the same object, so each one is a `val`. An `Any #read` can be such a tuple. In this branch, an `A` can't be one. A tuple fits `Any val` only if all of its parts are `val`, and no tuple is an `Animal`, because `Animal` has a method.

This function compiles now.
