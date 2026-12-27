## Fix wrong capabilities for viewpoints

`ponyc` could give a viewpoint that contains another viewpoint, such as `trn->A^->B` or a field read through `trn->A^`, a capability it can't safely have. A program could then have a `val` to an object that other code could still change through a `trn` or an `iso`.

This program compiled. It printed `0` and then `7`, although `c` is a `Counter val`:

```pony
class Counter
  var n: U64 = 0

class Owner

class Keep
  var c: Counter trn = Counter
  fun ref get(): Counter trn => c

interface Source[A: Owner #any]
  fun ref get(): trn->A^->Counter ref

actor Main
  new create(env: Env) =>
    let keep: Keep ref = Keep
    let c: Counter val = freeze[Owner val](keep).get()
    env.out.print(c.n.string())
    keep.c.n = 7
    env.out.print(c.n.string())

  fun freeze[A: Owner #read](keep: Keep ref): Source[trn->A] ref => keep
```

`ponyc` now rejects `freeze`. When `A` is `Owner val`, `get` on a `Source[trn->A]` returns a `Counter val`. `Keep.get` returns a `Counter trn`, and the `Keep` still has a reference to that object.

Reading a field had the same problem. Here `name` is a `Name box`, but `ponyc` let `read` return it as a `Name val`:

```pony
class Name

class Person
  let name: Name box
  new create(name': Name box) => name = name'

interface Source[A: Person trn]
  fun ref get(): trn->A^

primitive Reader
  fun read[A: Person trn](s: Source[A] ref): Name val => s.get().name
```

`ponyc` now rejects this. Return a `Name box` instead:

```pony
  fun read[A: Person trn](s: Source[A] ref): Name box => s.get().name
```

`ponyc` also accepted a viewpoint through something that can be a `tag`, although nothing can be read through a `tag`. When `A` is a `Person iso`, `box->A^` is a `Person tag`, but this compiled:

```pony
class Name
class Person

trait Reader[A, B]
  fun get(): A->B

primitive Names
  fun name[A: Person iso](r: Reader[box->A^, Name box] box): Name val => r.get()
```

`ponyc` now rejects using the result of `get` here. Use a type argument that can't be a `tag`.

Some programs that read through a type parameter with a union constraint no longer compile. This compiled:

```pony
class Owner
class Name
class Person
  let name: Name box
  new create(name': Name box) => name = name'

trait Source[O: (Owner ref | Owner val), A: Person trn]
  fun box get(): O->A^

primitive Reader
  fun read[O: (Owner ref | Owner val), A: Person trn](s: Source[O, A] box)
    : Name val
  =>
    s.get().name
```

Use a constraint without a union instead, such as `O: Owner val`.

Some valid programs that use viewpoints were rejected. When a local had no written type and its value was a viewpoint through a `val`, the local could be a `tag` instead of a `val`. Here, `x` was a `tag` when `B` was an `iso`, so `first` didn't compile. It compiles now:

```pony
class Holder[B]
  let f: B
  new create(b: B) => f = consume b

primitive First
  fun first[B](h: Holder[B] val): val->B =>
    let x = h.f
    x
```

A viewpoint through `T^->U` could also be a `tag` where it should be a `val`. With a `T` that is always an `iso` and a `U` that is always a `box`, `T^->U` is a `val`, so an `iso` read through it is now a `val`.

If `T` is always a `trn`, the type of a parameter, a field or a local can now be `trn->T^`, which is a `trn`, or `iso->T^`, which is an `iso`.
