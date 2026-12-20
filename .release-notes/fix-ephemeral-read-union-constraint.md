## Fix a field read through a consumed `iso` or `trn` becoming `val` for a type parameter with a union constraint

Reading a field that holds a `ref` through a consumed `iso` or `trn` gives the field's value as `iso^` or `trn^`, unless the field can hold two references to one object, such as a tuple of two `ref`s. In that case each reference is a `val`. For a field whose type is a type parameter, the result depends on the parameter's declared constraint. The result was wrong for a union constraint whose members that a tuple can fit are all sendable, such as `Any val`, beside a member that allows one `ref` but no tuple, such as a trait or a non-empty interface:

```pony
trait NonTuple
  fun tag marker()

class Cell[A]
  var item: A
  new create(a: A) => item = consume a

primitive Example
  fun read[A: (Any val | NonTuple ref)](h: Cell[A] iso): A =>
    (consume h).item
```

A tuple fits `Any val` only when its elements are `val`, and no tuple is a `NonTuple`, so `A` holds at most one `ref`. The compiler treated `A` as if it could be a tuple of `ref`s, made the read a `val`, and rejected the program because a `val` isn't an `A` when `A` is a `ref`. This program now compiles. The same holds when the union is one side of an `&` constraint, as in `((Any val | NonTuple ref) & Any #read)`.

Because the read is now an `iso^` or `trn^` and not a `val`, binding it to a local without a written type no longer compiles for such a constraint. The compiler can't yet give that local a type. Write the type on the local instead. Before:

```pony
fun read[A: (Any val | NonTuple ref)](h: Cell[A] iso): val->A =>
  let x = (consume h).item
  x
```

After:

```pony
fun read[A: (Any val | NonTuple ref)](h: Cell[A] iso): val->A =>
  let x: val->A = (consume h).item
  x
```
