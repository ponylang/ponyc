## Fix `this->` letting a `val` object hand out mutable data

A `this->` means the receiver of the method where you write it. The compiler mixed it up with the receiver of another method in several places. That could turn a `val` into a `ref`, or make a program crash.

**A `this->` in a type argument.** When the compiler checked a class against an interface, it gave a `this` in a type argument the same capability as the `this` of the methods it compared. This program compiled, and changed a `String val`:

```pony
interface I[R]
  fun box get(): R

class S
  var s: String ref
  new create(s': String ref) => s = s'
  fun box get(): this->String ref => s

class C
  fun box exploit(sb: S box): this->String ref =>
    let i: I[this->String ref] box = sb
    i.get()

actor Main
  new create(env: Env) =>
    let sv: S val = recover val S(String.>append("hello")) end
    let r: String ref = C.exploit(sv)
    r.append(" mutated")
    env.out.print(sv.get())
```

`S.get()` returns a `String val` for an `S val`, but `I[this->String ref]` promises a `String ref` if `exploit` is called on a `ref`. The check has to pass for `ref`, `val` and `box` now, and the assignment to `i` is an error.

The same goes for a `this->` in the constraint of a type parameter that the compared types use.

**A `this->` in a lambda, an object literal or a partial application.** If a type parameter with a `this->` in its constraint was used in one of these, the compiler took the `this` for the literal. This also changed a `val`:

```pony
interface I[R]
  fun box get(): R

class V
  let s: String val
  new create(s': String val) => s = s'
  fun box get(): String val => s

primitive P
  fun box exploit[X: I[this->String ref] #read](x: X): String ref =>
    let f = x~get()
    f()

actor Main
  new create(env: Env) =>
    let sv: String val = "hello".clone()
    let r: String ref = P.exploit[V ref](V(sv))
    r.append(" mutated")
    env.out.print(sv)
```

It's an error, "function body isn't the result type". The result of `f()` is a `this->String ref`.

**A lambda that gets its types from where you pass it.** In `list.filter({(s) => s.v > 1})` in a `box` method, the parameter's type has the `this` of that method. The program could crash, or skip elements. It works now.

In a lambda or an object literal, a type such as `this->String iso` now counts as an `iso` if its `this` can be a `ref`. Returning such a value twice is the error "can't use a consumed local or field in an expression". It compiled before, and gave you two references to one `iso`.

In a lambda or an object literal, error messages call the `this` of the method around it `outer this`.

### If your code no longer compiles

A class with a `this->` in the results of its own methods doesn't match an interface that has your method's `this->` in a type argument. This is an error now:

```pony
class Names
  let _names: Array[String ref] = Array[String ref]

  fun box all(): ReadSeq[this->String ref] box =>
    _names
```

Use `box->` in the type argument:

```pony
class Names
  let _names: Array[String ref] = Array[String ref]

  fun box all(): ReadSeq[box->String ref] box =>
    _names
```

A `this->` that you write in a lambda is the lambda's own. It doesn't match the `this` of the method around it any more, so this is an error:

```pony
use "collections"

class Names
  embed _list: List[String ref] = List[String ref]

  fun box long(): List[this->String ref!] =>
    _list.filter({(s: this->String ref!): Bool => s.size() > 10})
```

Leave out the types, and the lambda gets the right ones:

```pony
use "collections"

class Names
  embed _list: List[String ref] = List[String ref]

  fun box long(): List[this->String ref!] =>
    _list.filter({(s) => s.size() > 10})
```

In the pattern of a `match` in such a lambda, and if you write the types because you need an object literal, use `box->` where you had `this->`:

```pony
use "collections"

class Names
  embed _list: List[String ref] = List[String ref]

  fun box long(): List[this->String ref!] =>
    let wanted =
      object
        fun apply(s: box->String ref!): Bool => s.size() > 10
      end
    _list.filter({(s)(wanted) => wanted(s)})
```

A lambda with a `this->` in its types has to be a `box` lambda, which it is if you don't write a capability. With `{ref(s: this->String ref) => ...}`, you get the error "can only use 'this' for a viewpoint in a box function". Use `ref->` for a `ref` lambda, and the lambda's own capability in general.

You can't use `this->` in the provides list of an object literal, or in the type of a field or a capture of a literal. There, the `this` would be the literal. In a provides list, use `box->`, and in the result type of the method around it too:

```pony
// Before
fun box names(): Iterator[this->String ref] ref =>
  object ref is Iterator[this->String ref]

// After
fun box names(): Iterator[box->String ref] ref =>
  object ref is Iterator[box->String ref]
```

For a capture, leave out the type. Many programs with a `this->` in one of these places crashed the compiler, or were errors already.

In a `box` method, a captured field was a `box`. It's a `this->` now, so you can't assign a `box` to it in the lambda. A local that gets its type from it changes too: after `let r = [_foo]`, `r` is an `Array[this->Foo ref]`, and not an `Array[Foo box]`. If you need the `box`, give the capture a type, as in `{ref()(x: Foo box = _foo) => x = other}`.

`Generators.shuffled_iter` in `pony_test` had one of these mistakes in its own type. It returns a `Generator[Iterator[box->T!]]` now, and not a `Generator[Iterator[this->T!]]`. If `T` is a `ref`, the elements were a `val`, although your array still had a `ref` to them. They're a `box` now:

```pony
// Before
let g: Generator[Iterator[Foo val]] = Generators.shuffled_iter[Foo ref](foos)

// After
let g: Generator[Iterator[Foo box]] = Generators.shuffled_iter[Foo ref](foos)
```

## Let literals capture values with `this->` in a type argument

In a `box` method, a lambda, an object literal or a partial application couldn't capture a value whose type has a `this->` in a type argument. This was an error, and compiles now:

```pony
class A

class C
  let a: A = A

  fun f(): USize =>
    let arr = [a; a]
    let h = {()(arr): USize => arr.size()}
    h()
```

The type of `arr` is `Array[this->A ref]`. The compiler gave the captured value the type `Array[A box]`, which isn't the same.
