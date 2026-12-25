## Use one capability for `this` when calling a method on a union

A `fun box` method can use `this->` in its signature, so its types depend on the capability of the receiver. When the receiver was a union whose members have different capabilities, such as `(C ref | D trn)` or `(C val | D ref)`, the type checker used each member's own capability. The method that ran used one capability for all of them. The two could disagree about the type of the result, and a `match` on it could then run the wrong branch.

Now both use the same capability. If every member is `val`, `this` is `val`. If every member is `ref`, `trn` or `iso`, `this` is `ref`. Otherwise `this` is `box`.

Some calls that ponyc used to reject now compile. With `fun get(): this->String ref` in both `C` and `D`, `x.get()` on a `(C ref | D val)` is a `String box`. It used to be an error, because the members' methods had different types.

Other calls stop compiling. In some of them, the result is now a `box`:

```pony
class C
  let s: String ref = "abc".clone()
  fun get(): this->String ref => s

class D
  fun get(): String val => "d"

primitive P
  fun apply(x: (C val | D ref)): String val =>
    x.get()
```

`C.get` returns a `String box` here, because `this` is `box`. Use that type, or match on `x` first to call `get` on one member at a time:

```pony
primitive P
  fun apply(x: (C val | D ref)): String val =>
    match x
    | let c: C val => c.get()
    | let d: D ref => d.get()
    end
```

In others, the methods of the members no longer fit one signature, and the error is "a member of the union type has an incompatible method signature":

```pony
class C
  fun echo(a: String val): String val => a

class D
  let s: String ref = "abc".clone()
  fun echo(a: this->String ref): this->String ref => s

primitive P
  fun apply(x: (C ref | D val)): String box =>
    x.echo("a")
```

`D.echo` takes and returns a `String box` here. Match on `x` first:

```pony
primitive P
  fun apply(x: (C ref | D val)): String box =>
    match x
    | let c: C ref => c.echo("a")
    | let d: D val => d.echo("a")
    end
```

A type argument has to fit the same capability. This used to compile, and now the error is "type argument is outside its constraint":

```pony
class Holder[A]

class C
  fun hold[A: Holder[this->String ref] ref](a: A) => None

class D
  fun hold[A: Any ref](a: A) => None

primitive P
  fun apply(x: (C ref | D val)) =>
    x.hold[Holder[String ref] ref](Holder[String ref])
```

Use the type for `box`:

```pony
primitive P
  fun apply(x: (C ref | D val)) =>
    x.hold[Holder[String box] ref](Holder[String box])
```

Other calls with a type argument like that already failed, with an error such as "can't find a compatible 'm' method on type '(I1 ref | I2 ref)'". Now the type checker reports them.

If you pass `addressof x.get` to C and `x` is a union, check the C function. The pointer has the signature with the new types, so a result that used to be an object can now be a tuple. ponyc can't tell you when the C side no longer fits.

Two kinds of calls can still run the wrong branch. One is a call on a type parameter when its type argument is a union whose members have different capabilities. The other is a call on a union when the capability of a member depends on a type parameter, or on the `this` of the method that makes the call. A union that a `fun box` reads from a field is an example of that. It works if the other members are enough to make `this` a `box`.
