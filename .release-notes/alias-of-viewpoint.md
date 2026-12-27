## Fix a `tag` being accepted as a `val` through the alias of a viewpoint

`ponyc` could accept a `tag` as a `val`, so a program could see a `val` change. This happened with the alias of a viewpoint such as `W->Counter iso`, where `W` can be a `ref` or a `val`. If `W` is a `val`, the viewpoint is a `val`, and so is its alias. `ponyc` made the alias a `tag` for every `W`.

This program compiled. It printed `0` and then `7`, although `v` is a `Counter val`:

```pony
class Counter
  var n: U32 = 0

class Owner

class Keep[T: Any #any]
  let v: T!
  new create(x: T!) => v = x
  fun get(): this->T! => v

primitive P
  fun f[W: Owner #read](x: Counter tag): Keep[W->Counter iso] =>
    Keep[W->Counter iso](x)

actor Main
  new create(env: Env) =>
    let c: Counter ref = Counter
    let k: Keep[Counter val] = P.f[Owner val](c)
    let v: Counter val = k.get()
    env.out.print(v.n.string())
    c.n = 7
    env.out.print(v.n.string())
```

This program is an error now. To fix it, change the parameter `x` of `f` to a `Counter val`, which fits for each `W`. `Main` then has to pass a `val`:

```pony
primitive P
  fun f[W: Owner #read](x: Counter val): Keep[W->Counter iso] =>
    Keep[W->Counter iso](x)

actor Main
  new create(env: Env) =>
    let c: Counter val = Counter
    let k: Keep[Counter val] = P.f[Owner val](c)
```

`ponyc` can also infer another type now for a type argument, for the elements of an array literal, and for a local without a written type. In `Cell(_a)` below, `ponyc` inferred `this->A!`, which applies the `!` to `A` alone. Now it infers the alias of the whole viewpoint, which errors show as `(this->A #any)!`. The two types differ if `A` can be an `iso`:

```pony
class Cell[X]
  var v: X
  new create(x: X) => v = consume x

class Q[A]
  let _a: A
  new create(a: A) => _a = consume a

  fun cell(): Cell[this->A!] => Cell(_a)

  fun local(y: this->A!) =>
    var x = _a
    x = y
```

Both methods are errors now. Write `this->A!` where `ponyc` inferred it before:

```pony
  fun cell(): Cell[this->A!] => Cell[this->A!](_a)

  fun local(y: this->A!) =>
    var x: this->A! = _a
    x = y
```

If a local without a written type holds an array literal, the literal can need its element type too: `let r = [as this->A!: _a]`.

If you want the type that `ponyc` infers now, write it with a type alias. The call can then stay as it is:

```pony
type Id[X] is X

class Q[A]
  let _a: A
  new create(a: A) => _a = consume a

  fun cell(): Cell[Id[this->A]!] => Cell(_a)
```

A `match` or an `iftype` on an inferred type can also give another result. For a `Q[Counter iso]` that is a `val`, `Cell(_a)` is a `Cell[Counter val]` now. It was a `Cell[Counter tag]`.
