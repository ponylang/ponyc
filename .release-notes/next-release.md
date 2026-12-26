## Fix `http_client` missing a response to a request that is still being sent

A server can respond before it has read all of a request, for example to reject a large upload. If it then stopped reading, `http_client` didn't deliver the response. The client waited for the server to read the rest of the request, and a program with a deadline saw a timeout instead of the server's answer.

`http_client` now keeps reading while it sends, so it can deliver the response while part of the request is still unsent.

- If you close the connection then, the unsent part of the request is dropped. That's also the case if the server responds early but still wants the rest.
- If you send the next request on the same connection, `send_request()` returns the new `SendRequestQueued`. The request is sent after the rest of the first one. If the connection closes before that, it isn't sent and `on_closed()` is called.
- `RedirectFollower` follows such an early redirect on a new connection. A timer that you set with `set_timer()` ends with the old connection.

This also fixes some calls that `http_client` made in the wrong order or too often:

- If the server ended a response by closing the connection, and you called `send_request()` in `on_response_complete()`, `on_closed()` was called twice.
- If you called `close()` in `on_response()` or `on_body_chunk()`, `on_response_complete()` could still be called after `on_closed()`.
- If you called `close()` in `on_closed()`, `on_closed()` was called again, without end.
- If a connection closed in the middle of a redirect response, `RedirectFollower` didn't call `on_closed()`.
- If `RedirectFollower.send_request()` returned `ResponsePending`, a redirect could be decided from the request that was refused.

## Add `SendRequestQueued` to the results of `send_request()` in `http_client`

`HTTPClientConnection.send_request()` and `RedirectFollower.send_request()` can now return `SendRequestQueued`. You get it if a server responds before it has read all of a request, and you send the next request on the same connection before the first one is completely sent. The new request waits until then.

If you match on the result exhaustively, you have to add a case for it.

Before:

```pony
match \exhaustive\ _http.send_request(request)
| SendRequestOK => None
| ConnectionClosed => reconnect()
| ResponsePending => try_later(request)
end
```

After:

```pony
match \exhaustive\ _http.send_request(request)
| SendRequestOK => None
| SendRequestQueued => None // it's sent after the request before it
| ConnectionClosed => reconnect()
| ResponsePending => try_later(request)
end
```

## Fix calls that ran the wrong default argument

A call that leaves out an argument now runs the default argument of the method that runs. Before, it ran the default argument of the receiver's static type. For a union or an intersection, that was the first member that fit, so the order of the members could change the result.

```pony
trait T
  fun foo(x: String = "trait"): String
  fun bar(): String => foo()

class C is T
  new create() => None
  fun foo(x: String = "class"): String => x

class D
  fun foo(x: String = "other"): String => x

actor Main
  new create(env: Env) =>
    let t: T = C
    let u: (D | C) = C
    env.out.print(t.foo() + " " + C.bar() + " " + u.foo())
```

This printed `trait class other`. It now prints `class class class`.

The same goes for a call on a type parameter, for a behavior or a constructor that is called through a trait, and for a call in generic code to a method with `iftype` specializations. That call ran the body of a specialization with the default argument of the method without a guard. It now runs the default argument of the specialization.

A partial application that leaves out the argument, such as `t~foo()`, still uses the default argument of the receiver's static type.

## Fix valid calls rejected because of an omitted argument

A call that leaves out an argument was rejected in these cases, although the default argument can't cause a problem:

- The default argument isn't sendable, and the receiver is an `iso` or a `trn`, or comes from outside of the `recover` block that the call is in. A default argument can't use anything of the caller's, so the call is safe. The same goes for a constructor call whose result has to become an `iso`, `trn` or `val`.
- The call is made while a field is consumed. The default argument of the receiver's static type uses that field, but no default argument that can run does.
- The call is in a `_final` method. The default argument of the receiver's static type sends a message, but no default argument that can run does.
- The call is in a `\noalloc\` method. The default argument of the receiver's static type allocates, but no default argument that can run does.

In a `_final` method, or while a field is consumed, `ponyc` has to know which types the receiver can have. If it only knows a trait or an interface, the call is still an error.

This program compiles now:

```pony
class C
  new create() => None
  fun ref fill(from: Array[U8] = Array[U8]) => None

primitive P
  fun apply(c: C iso): C iso^ =>
    c.fill()
    consume c
```

## Require matching default arguments in subtypes

If a method of a trait or an interface has a default argument for a parameter, a type that provides the trait or interface, or is used as one, must now have a default argument for that parameter in its own method. The values can differ. Without this rule, a call could leave out an argument for which the method that runs has no default. A `= __loc` default only matches another `= __loc`.

```pony
use "random"

// Before
class Counter is Random
  var _n: U64
  new create(x: U64, y: U64) => _n = x + y
  fun ref next(): U64 => _n = _n + 1; _n

// After
class Counter is Random
  var _n: U64
  new create(x: U64 = 5489, y: U64 = 0) => _n = x + y
  fun ref next(): U64 => _n = _n + 1; _n
```

The same goes for a lambda and for a partial application that is used as such an interface. A partial application takes its default arguments from the method that it applies.

```pony
interface val Handler
  fun apply(req: String, status: U16 = 200): String

primitive Replies
  // Before
  fun reply(req: String, status: U16): String => req + status.string()

  // After
  fun reply(req: String, status: U16 = 200): String => req + status.string()

primitive Handlers
  fun partial(): Handler => Replies~reply()

  // Before
  fun lambda(): Handler => {(req, status) => req + status.string()}

  // After
  fun lambda(): Handler => {(req, status = 200) => req + status.string()}
```

In the standard library, this affects your own implementations of these types:

- `Random`: `create`
- `ResizableSeq`: `create`, `append` and `concat`
- `InputStream`: `apply`
- `TCPBackend`: `listen`, `connect` and `sendv`
- `UDPBackend`: `bind`
- `ConnectedUDPBackend`: `bind` and `connect`

A `match`, an `as` or an `iftype` can also give another result, without an error. A type that lacks a default argument that an interface has isn't that interface anymore:

```pony
interface Greeter
  fun greet(name: String = "you"): String

class Hello
  new create() => None
  fun greet(name: String): String => "Hello, " + name

actor Main
  new create(env: Env) =>
    let x: Any ref = Hello
    match x
    | let g: Greeter => env.out.print(g.greet("me"))
    else env.out.print("not a Greeter")
    end
```

This printed `Hello, me`. It now prints `not a Greeter`, until `Hello.greet` has a default argument.

An `iftype` specialization must have a default argument wherever the method without a guard has one. The rule for `= __loc` is the same.

```pony
// Before
class C[A: Any val]
  fun f(x: USize): USize iftype A <: U8 => x
  fun f(x: USize = 7): USize => x

// After
class C[A: Any val]
  fun f(x: USize = 7): USize iftype A <: U8 => x
  fun f(x: USize = 7): USize => x
```

A specialization can still have a default argument that the method without a guard doesn't have. If the type arguments select it, a call can leave out the argument. That is now an error if the program also uses the type with a type argument that differs only in a `^`, such as `Cell[String iso]` and `Cell[String iso^]`, and only one of the two selects that specialization. `ponyc` compiles one method for both types. Before, such a call could run the wrong specialization. To fix the error, use the same type argument in both places.

## Check every member's default argument when a call on a union or an intersection omits one

A call on a union can only leave out an argument if the method of every member has a default argument for it. Before, some of these calls compiled in one order of the members, and passed the default argument of one member to the method of another.

```pony
class Foo
  fun string(x: String = "foo"): String => x

class Bar
  fun string(x: String): String => x

primitive P
  // Before
  fun apply(x: (Foo | Bar)): String => x.string()

  // After
  fun apply(x: (Foo | Bar)): String => x.string("foo")
```

A call on an intersection can leave out an argument if the method of at least one member has a default argument for it. In both cases, the call is an error if some of the default arguments are `= __loc` and others aren't.

A partial application, such as `x~string()`, doesn't follow these rules yet.

## Check the default arguments that can run in `_final` and `\noalloc\` methods

In a `_final` method, a call that leaves out an argument is now an error if the default argument that runs can send a message or create an actor. Before, `ponyc` checked the default argument of the receiver's static type.

In a release build, a call in a `\noalloc\` method that goes through a trait, an interface, a union or an intersection and leaves out an argument is now an error if a default argument that can run allocates.

The same goes for such a call in a method without `\noalloc\` that a `\noalloc\` method calls. It's also an error if the default argument needs a box to become the parameter's type, such as a `U64` that becomes a `(U64 | None)`, and the optimizer can't remove the box.

To fix the error, write the argument in the call:

```pony
actor Log
  new create() => None

interface val Cleaner
  fun clean(log: (Log | None) = None)

primitive Loud
  fun clean(log: (Log | None) = Log) => None

primitive Use[A: Cleaner]
  // Before
  fun apply(a: A) => a.clean()

  // After
  fun apply(a: A) => a.clean(None)

class File
  fun _final() => Use[Loud](Loud)
```

## Add `TokenIds.tk_omittedarg` to `pony_compiler`

`TokenIds.tk_omittedarg()` is the ID of the node for an argument that a call leaves out and that the method that runs fills in.

```pony
fun describe(arg: AST box): String =>
  if arg.id() == TokenIds.tk_omittedarg() then
    "the default argument of the method that runs"
  else
    TokenIds.string(arg.id())
  end
```

## Change how `pony_compiler` represents an argument that a call leaves out

When a call leaves out an argument, the argument in the AST can now be a node with the ID `TokenIds.tk_omittedarg()`. It has no children and no type. Before, it was a copy of a default argument. It is still a copy if the receiver's type is one class, actor, primitive or struct and the method has no `iftype` specializations. For `= __loc`, it is still the caller's location. `AST.visit` and `PositionIndex` skip the new node and the copies.

```pony
// Before
let value = arg.child() as AST box

// After
if arg.id() != TokenIds.tk_omittedarg() then
  let value = arg.child() as AST box
end
```

The values of the tokens after `tk_omittedarg` in `TokenIds`, such as `tk_newline`, change. Use the methods of `TokenIds` and not the numbers.

## Fix valid matches and garbage collection traces rejected due to disjoint intersection members

When a `match` or `as` expression compared an intersection type against another type, a capability mismatch on one intersection member overrode a type mismatch on another member. As a result, `ponyc` rejected valid matches where one member of the intersection proved the two types could never share a value:

```pony
trait T1
trait T2
class C is T1

primitive P
  fun f(x: ((T1 tag & T2 tag) | C iso)): (C iso | None) =>
    match consume x
    | let c: C iso => consume c
    end
```

`C` does not provide `T2`, so a `C` cannot inhabit `(T1 tag & T2 tag)`. `ponyc` now compiles this match, as well as similar matches with an intersection pattern (`match d | let t: (Any iso & OtherInterface iso) => ... end`) or intersection operand (`match e | (let a: A, let b: B) => ... end`) where one intersection member rules out a match. In addition, when a program passes a value of type `((T1 tag & T2 tag) | C iso)` across actors, garbage collection now traces `C iso` as mutable instead of opaque.

## Reject impossible matches of a union against an intersection pattern

`ponyc` previously compiled some `match` cases where a union value (or a type alias, type parameter, or viewpoint reaching a union) was matched against an intersection pattern that no arm of the union could satisfy:

```pony
trait T1
trait T2
class A is T1
class B is T2

primitive P
  fun bad(x: (A | B)) =>
    match x
    | let y: (T1 & T2) => None
    end
```

Neither `A` nor `B` provides both `T1` and `T2`, so the case could never match at runtime. `ponyc` now rejects these cases at compile time with `"this pattern can never match"`. It does the same for a type parameter whose constraint combines a union with another type, such as `W: (X & T3)` where `X` is `(A | B)`, and for one that an `iftype` narrows that way. Remove unreachable intersection cases, or include a concrete type in the union that provides every member of the intersection:

Before:

```pony
primitive P
  fun f(x: (A | B)) =>
    match x
    | let y: (T1 & T2) => None
    end
```

After:

```pony
class C is (T1 & T2)

primitive P
  fun f(x: (A | B | C)) =>
    match x
    | let y: (T1 & T2) => None
    end
```

## Report undecided match and trace checks when a capability-denying intersection member sits beside a stopped member

When an intersection has one member whose capability does not fit and another member whose subtype check stops before deciding (for example, a recursive generic interface), proving the stopped member disjoint changes the result from a capability error to a non-match. Previously, `ponyc` let the capability-denying member settle the intersection without reporting that the sibling check stopped. `ponyc` now treats the intersection as undecided until a non-stopped member proves disjointness (or, for an intersection operand during garbage collection tracing with no rejecting member, an unstopped member accepts). If you hit an undecided match or trace error on such a type, simplify the recursive interface or declare the relationship explicitly with `is`.

## Fix writes to a `val` through the value of a `try`, `with`, or loop

Some code runs after the value of an expression has been evaluated: the `then` clause of a `try`, the `dispose` calls of a `with` block, and the condition of a loop, which includes `has_next` in a `for` loop. That code could move an `iso` or a `trn` object into a `val`, while the value of the expression was still an `iso` or a `trn`. The program could then change the `val`. This one printed `5`:

```pony
class X
  var n: U64 = 0

actor Main
  var _x: X iso = recover X end
  var _shared: (X val | None) = None

  fun ref share() =>
    _shared = (_x = recover X end)

  fun check() ? =>
    if _shared isnt None then error end

  new create(env: Env) =>
    // `share` moves the object into a `val` before the write.
    (try check()?; _x else recover X end then share() end).n = 5

    match _shared
    | let x: X val => env.out.print(x.n.string())
    end
```

The program above no longer compiles, because such a value now has the type of an alias. The same applies to the value of a `break` or a `return` that leaves a `try` with a `then` clause or a `with` block. "Alias the value of a `try`, `with`, or loop when other code runs before its use" describes the code that you have to change.

## Alias the value of a `try`, `with`, or loop when other code runs before its use

The value of these expressions now has the type of an alias, `tag` for an `iso` and `box` for a `trn`:

- the body or the `else` of a `try` with a `then` clause
- the body of a `with` block
- the body of a `while`, `repeat`, or `for` loop
- the value of a `break` or a `return` that leaves a `try` with a `then` clause or a `with` block

For a type parameter `A` that can be an `iso` or a `trn`, the type is `A!`. You need to change code that uses such a value as an `iso` or a `trn`. Consume a local variable. For a field, or for a variable from outside a loop, use it after the block:

Before:

```pony
let x: X iso = recover X end
(try check()?; x else recover X end then share() end).n = 5
```

After:

```pony
let x: X iso = recover X end
(try check()?; consume x else recover X end then share() end).n = 5
```

A value that is already consumed or newly created keeps its type. So does a local variable or parameter that a function returns, because Pony consumes it. Pony doesn't consume the value of a `break`, so a local variable there needs `break consume x`.

A generic function that returns such a value has to return `A!`, or `A` needs a constraint that rules out `iso` and `trn`, such as `Any val`:

Before:

```pony
fun final[A](i: Iterator[A]): A ? =>
  while i.has_next() do i.next()? else error end
```

After:

```pony
fun final[A](i: Iterator[A]): A! ? =>
  while i.has_next() do i.next()? else error end
```

## Change the result type of `Iter.last` to `A!`

`Iter.last` in `itertools` calls the iterator's `has_next` while it holds the value that it returns, and `has_next` could move an `iso` or a `trn` object into a `val`. `Iter.last` now returns `A!` instead of `A`. This makes no difference for an iterator of `ref`, `val`, `box`, or `tag` values. For an `iso` iterator you get a `tag`, and for a `trn` iterator you get a `box`.

A generic function that returns the result has to return `A!` too, unless the constraint of `A` rules out `iso` and `trn`:

Before:

```pony
fun final[A](i: Iterator[A]): A ? =>
  Iter[A](i).last()?
```

After:

```pony
fun final[A](i: Iterator[A]): A! ? =>
  Iter[A](i).last()?
```

## Fix union-typed array literals bypassing implicit `recover iso` capability checks

When an array literal without an explicit element type had a union expected type with multiple candidate element types, `ponyc` checked the elements before applying implicit `recover iso`. As a result, recover-block capability checks did not run on those elements. A caller could place a mutable `ref` local into an `iso`, `val`, or `trn` array, send it to another actor, and continue mutating the same object locally, causing a data race:

```pony
class Holder
  var n: U8 = 0

actor Other
  be steal(xs: (Array[Holder ref] iso | Array[U32] iso)) => None

actor Main
  new create(env: Env) =>
    let h: Holder ref = Holder
    Other.steal([h]) // now rejected
    h.n = 42
```

When every `Array`-compatible branch of the expected type requires recovery, `ponyc` now wraps the literal in `recover iso` before checking its elements, so non-sendable references and mutations are rejected.

## Do not implicitly recover omitted-element-type array literals for mixed-capability unions

When an expected union type can accept an unrecovered `Array` (such as `Array[Holder ref] ref` or `Array[T] box`) alongside a recovered branch (such as `Array[U32] iso` or `Array[U32] val`), `ponyc` checks elements of an array literal without an explicit element type outside `recover` and no longer wraps the literal in `recover iso` afterward.

Before:

```pony
class Holder
  var n: U8 = 0

actor Main
  new create(env: Env) =>
    let a: (Array[Holder ref] ref | Array[U32] iso) = [U32(1)]
```

After (wrap the literal in `recover iso` or write the element type with `as`):

```pony
class Holder
  var n: U8 = 0

actor Main
  new create(env: Env) =>
    let a: (Array[Holder ref] ref | Array[U32] iso) = recover iso [U32(1)] end
    let b: (Array[Holder ref] ref | Array[U32] iso) = [as U32: U32(1)]
```

## Fix type argument inference with an array literal that isn't the value of an argument

An array literal in an argument could keep `ponyc` from using the argument to infer a type argument, even if the literal wasn't its value. In this program, the first call compiled, and the second one was an error. Only the condition is different:

```pony
primitive P
  fun two[A: Any val](x: A, y: A) => None

  fun apply(c: Bool) =>
    two(U8(1), if c then U8(1) else None end)
    two(U8(1), if [true].contains(c) then U8(1) else None end)
```

Both calls now compile. The same happened with an array literal in the condition of a `while` or a `repeat`, in the operand or a guard of a `match`, and in the `then` of a `try`. It also happened with one that a method is called on, such as `[U8(1)].size()` in `two(None, if c then [U8(1)].size() else None end)`.

## Reject calls that only compiled because of an unrelated array literal

Some generic calls compiled only because an argument had an array literal that wasn't its value. This one compiled with `if [true].contains(c)`, but not with `if c`:

```pony
primitive P
  fun app[A: Any val](x: A, y: Array[A] val) => None

  fun apply(c: Bool, v: Array[U8] val) =>
    app(U8(1), if [true].contains(c) then [as U8: 3] else v end)
```

`[as U8: 3]` is only an `Array[U8] val` if the type of the parameter is known. Without that, it's an `Array[U8] ref`, which doesn't fit. Now the call is an error with both conditions. Write the type argument.

Before:

```pony
    app(U8(1), if [true].contains(c) then [as U8: 3] else v end)
```

After:

```pony
    app[U8](U8(1), if [true].contains(c) then [as U8: 3] else v end)
```

`ponyc` can also infer another type argument than before. Here it inferred `Square` from `s`, because it didn't use the `if`. Now it uses the `if` too and infers `Shape`, so the assignment is an error:

```pony
trait val Shape
trait val Square is Shape

interface val Eater[A: Any val]
  fun eat(x: A)

primitive P
  fun feed[A: Any val](eater: Eater[A], x: A): Array[A] => [x]

  fun apply(c: Bool, e: Eater[Shape], s: Square) =>
    let a: Array[Square] = feed(if [true].contains(c) then e else e end, s)
```

Write `feed[Square]` to keep the old type. The same goes for `[e](0)?` in place of the `if`, because the array literal isn't the value of the argument there either.

## Fix inferred type arguments that depend on the order of the arguments

When the arguments of a generic call give more than one type for a type parameter, whether the call compiled could depend on the order of the arguments. The first of these calls was an error, although `Animal` works for all three arguments:

```pony
trait val Animal
primitive Cat is Animal
primitive Dog is Animal

primitive Shelter
  fun admit[A: Any val](x: A, y: A, z: A) => None

  fun apply(animal: Animal) =>
    admit(Cat, Dog, animal)
    admit(animal, Cat, Dog)
```

Both calls now compile, and `A` is `Animal`. A call that also passes an `Array[Animal]` for an `Array[A]` parameter had the same problem. It was an error if the array came after two arguments with unrelated types. Now it compiles in any order.

## Fix the types in the error for conflicting type arguments

If a type parameter is only a part of a parameter's type, the error for conflicting type arguments named the type of the whole argument. For an `Array[U8]` passed as an `Array[A]`, it said that the argument gives `Array[U8 val] ref` for `A`. It now says `U8 val`.

## Reject inferred type arguments that depend on the order of types

Two types can be subtypes of each other without being the same type, such as two interfaces with the same methods, an interface and a lambda type, or a type parameter and the class that is its constraint. If the arguments of a generic call gave both of them for one type parameter, `ponyc` picked one by the order of the arguments or of the types in an intersection. If the interfaces name a parameter differently, that could change what a named argument means. This program printed `23` and then `32`:

```pony
interface val WidthFirst
  fun area(width: U32, height: U32): U32

interface val HeightFirst
  fun area(height: U32, width: U32): U32

primitive Shape is (WidthFirst & HeightFirst)
  fun area(x: U32, y: U32): U32 => (x * 10) + y

interface val Get[T: Any val]
  fun get(): T

primitive GetShape
  fun get(): Shape => Shape

primitive Call
  fun apply[T: Any val](g: Get[T]): T => g.get()

actor Main
  new create(env: Env) =>
    let a: (Get[WidthFirst] & Get[HeightFirst]) = GetShape
    let b: (Get[HeightFirst] & Get[WidthFirst]) = GetShape
    env.out.print(Call(a).area(where width = 2, height = 3).string())
    env.out.print(Call(b).area(where width = 2, height = 3).string())
```

The result also depended on the order of the types after `is`, even for unrelated types. For a `primitive Both is (Sink[Cat] & Sink[Dog])` passed as a `Sink[T]`, `T` was `Cat`. With the two swapped, it was `Dog`.

Such a call is now an error, even if the type parameter has a default type argument. There's one exception. If every one of the types comes from a whole argument, as in `same(a, b)` for a `fun same[A: Any val](x: A, y: A)`, another argument can still settle it. That argument can have a type that all the arguments fit, or it can give the exact type, such as an `Array[WidthFirst]` for an `Array[A]` parameter. To fix your code, write the type argument.

Before:

```pony
    env.out.print(Call(a).area(where width = 2, height = 3).string())
```

After:

```pony
    env.out.print(Call[WidthFirst](a).area(where width = 2, height = 3).string())
```

A recursive type alias and the type that it names are two different types here as well. With `type Tree is (None | (U8, Array[Tree]))`, a call that gets a `Tree` and a `(None | (U8, Array[Tree]))` for the same type parameter also needs the type argument.

## Fix calls on unions and intersections that depend on the order of the types

Two different types are equivalent if each is a subtype of the other, such as two interfaces with the same methods. They can still name parameters differently. If the types in a union or an intersection had the same method with equivalent signatures, a call took its result type and its parameter types from only one of them. So the order of the types could change what a named argument meant. In this example, `shape.area` got `(2, 3)`. With `(Array[HeightFirst] | Array[WidthFirst])`, it got `(3, 2)`:

```pony
interface val WidthFirst
  fun area(width: U32, height: U32): U32

interface val HeightFirst
  fun area(height: U32, width: U32): U32

primitive Areas
  fun total(shapes: (Array[WidthFirst] | Array[HeightFirst])): U32 =>
    var sum: U32 = 0
    for shape in shapes.values() do
      sum = sum + shape.area(where width = 2, height = 3)
    end
    sum
```

Now `shape` is a `(WidthFirst | HeightFirst)`, and passing `width` by name is an error. Pass the arguments by position, or give `shape` the type that you mean:

```pony
    for shape in shapes.values() do
      let s: WidthFirst = shape
      sum = sum + s.area(where width = 2, height = 3)
    end
```

The order also mattered for the parameter types of a lambda that you pass to such a call, for the result of a partial application, and for the value of an `if`, a `match` or an array literal with equivalent tuples. They have the types of all members now too.

## Reject calls on unions and intersections whose types can't be combined

The result of a call on a union is the union of what the members' methods return. On an intersection, it's the intersection. Some types can't be combined like that: a union can't have a struct, a pointer or a bare lambda as a member, and an intersection can't have those or a class, an actor or a primitive. If the methods returned equivalent types of these kinds, the call took the first one. Now it's an error:

```pony
primitive P
  fun f(a: (Array[WidthFirst] | Array[HeightFirst])) =>
    a.cpointer()
```

Give the receiver the type of one member first. If it's a union of types that aren't equivalent, use a `match` with a case for each:

```pony
primitive P
  fun f(a: (Array[WidthFirst] | Array[HeightFirst])) =>
    let w: Array[WidthFirst] = a
    w.cpointer()
```

The types of a parameter are combined the other way around: the intersection on a union, and the union on an intersection. If there's no such type, these are errors now:

- a partial application that leaves the parameter out, and an `addressof`
- a lambda argument that gets its types from the parameter, also in an array literal
- on an intersection, any argument for it

If the methods return one class with type arguments that are equivalent but not the same, such as `C[WidthFirst]` and `C[HeightFirst]`, a call on a union now gives `(C[WidthFirst] | C[HeightFirst])`. You can't read a field of a union, so give the result one of the types first: `let c: C[WidthFirst] = x.f()`. The same goes for an element of the tuple that an `if`, a `match` or an array literal gives for two equivalent tuples.

There's one exception to both. If two types only differ where one has a type parameter and the other has a type that is equivalent to it, the result has the type parameter, whatever the order is. In an `iftype A <: F64`, `Array[A]` and `Array[F64]` give an `Array[A]`.

`ponyc` can't infer `A` for a parameter such as `Iterator[A]` from a union of two equivalent types. So `Iter(shapes.values())` needs its type argument now, if `shapes` is an `(Array[WidthFirst] | Array[HeightFirst])`: `Iter[WidthFirst](shapes.values())`.

## Fix wrong memory access with unions of tuples

If one tuple in a union includes all the others, the union is the same type as that tuple. In `((I2, U32) | (I1, U32))` below, every `I2` is an `I1`, so an `Array[(I1, U32)]` is also an `Array[((I2, U32) | (I1, U32))]`. But `ponyc` stored a tuple in place and a union as a pointer. This program wrote a pointer into the array where a tuple belongs, and printed `0`:

```pony
interface val I1
  fun f(a: U8): U8

interface val I2
  fun f(b: U8): U8

primitive P is (I1 & I2)
  fun f(x: U8): U8 => x

primitive Push
  fun apply[X: Any val](a: Array[(X | (I1, U32))], x: X) =>
    a.push(x)

actor Main
  new create(env: Env) =>
    let a = Array[(I1, U32)]
    Push[(I2, U32)](a, (P, 77))
    try env.out.print(a(0)?._2.string()) end
```

It prints `77` now, because both are stored in place. In this example, the two are also one type when the program runs. Before, a `match` could take the wrong case for a class with such a type argument, and calling a behaviour of an actor with one could crash.

A bare lambda with such a union in its type could crash the program, or fail to compile with an LLVM verification error. If a method had one in its signature, C could crash when it called the method through `addressof`. A call through a function pointer from C could give a wrong number. These programs work now.

## Fix matches that bind a tuple as a narrower type

`ponyc` crashed if a type argument was a tuple such as `((U64 | None), Bool)`, and a case of a `match` bound the whole tuple as a narrower type, such as `(U64, Bool)`. Now the case matches if each element has the right type when the program runs. This prints `pair`:

```pony
type Pair is (U64, Bool)

primitive P
  fun f[A: Any val](x: A): String =>
    match x
    | let p: Pair => "pair"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[((U64 | None), Bool)]((U64(7), true)))
```

A `match` could also skip a case for a tuple with an interface or a trait in it. With `class val One` and an `Any val` that holds an `(Any val, U32)` with a `One` in it, the case `| let p: ((One, U32) | None) =>` didn't match. It does now.

## Store more unions of tuples in place

A union of tuples is stored in place if one of its tuples includes all the others, and capabilities don't count for that. `((String ref, U8) | (String val, U8))` is an example. It was a pointer before. In most programs, you don't have to change anything. There are a few exceptions.

A bare function, a bare lambda and a method that C calls through `addressof` now take and return such a union by value, like a tuple. C has to do the same. We recommend against tuples there, because C often passes a struct in another way than Pony passes a tuple. Use a `struct` or separate parameters. If you keep the union, change the C code. This is the C code for `@{(((String ref, U64) | (String val, U64))): U64}` before:

```c
typedef struct { void* descriptor; void* string; uint64_t number; } boxed_t;

uint64_t number(boxed_t* t) { return t->number; }
```

And after:

```c
typedef struct { void* string; uint64_t number; } pair_t;

uint64_t number(pair_t t) { return t.number; }
```

You can't pass such a union to a C function with `@` any more, or get one as the result. `ponyc` reports the same errors as for a tuple: "cannot pass tuples as FFI arguments" and "an FFI function cannot return a tuple". In generic code, you get the error if the type arguments make the union a tuple. C got a pointer to a boxed tuple before. Pass a class, a `struct` or separate arguments instead:

```pony
// Before
use @send[None](message: ((String ref, U64) | (String val, U64)))

// After
use @send[None](text: Pointer[U8] tag, id: U64)
```

C code that reads the fields of a Pony `struct`, or the elements of an array through `cpointer`, finds the tuple itself where the pointer was.

Assigning such a union to a wider type, such as `(T | None)` or `Any val`, allocates memory now, so `ponyc` can reject a `\noalloc\` method that does it. The same goes for a `match` in a `\noalloc\` method that binds a value as a union of tuples, if the program also has a wider tuple type.

A method of a `\c_api\` type that takes or returns such a union isn't in the C header any more, like a method with a tuple. A method that returns a union of only `None`, such as `(None ref | None val)`, is a `void` function there now.

A few rare programs don't compile any more. How `ponyc` stores a union depends on whether one tuple includes the others, and it can't decide that if two generic interfaces in them get bigger with each method call:

```pony
interface val Grow1[A]
  fun next(): Grow1[Array[A]]

interface val Grow2[A]
  fun next(): Grow2[Array[A]]

type Either is ((Grow1[U8], String) | (Grow2[U8], String))
```

If the program has a value of the type `Either`, such as a capture in a `match`, you get the error "can't compile this type: the compiler can't decide whether one of the tuples in the union includes all the others, and that decides how a value is stored". You also get it for an FFI call with that type, even in a method that the program never calls. To fix it, use the same interface in both tuples, or a class in place of one of the tuples.

You can also get the error "can't compile this type: the program also uses a type that only differs from it in a '^', and that decides how a value is stored". That happens if a program uses a generic class with type arguments that only differ in a `^`, such as `K[String iso]` and `K[String iso^]`, both in tuples of such a union, and only one of the two fits an interface in the union. Such a program could read wrong memory before, but some of them worked. To fix it, use the same type argument in both places.

## Fix false constraint errors for lambdas and object literals in an `iftype`

`ponyc` rejected a lambda, an object literal or a partial application in an `iftype` branch if the condition changed the capability of a type parameter, and the literal used another one whose constraint names it:

```pony
class C
class Holder[X: C #any]

primitive P
  fun f[A: C #any, B: Holder[A] ref](b: B) =>
    iftype A <: C box then
      let same = {(x: B): B => x}
      same(b)
    end
```

This gave the error `type argument is outside its constraint`. It compiles now. A lambda type that you write in the branch, such as `let same: {(B): B} = {(x: B): B => x}`, still gives this error.

## Fix `ponyc` rejecting some viewpoints of a type parameter with a union constraint

When the constraint of a type parameter `U` is a union, `this->U` is one of the viewpoints of its members. `ponyc` rejected some uses of that, such as this one:

```pony
class A

class C[U: (A ref | None)]
  let y: U
  new create(y': U) => y = y'
  fun get(): this->(A | None) => y
```

`U` is an `A ref` or a `None`, so `this->U` is a `this->A` or a `None`. The error was "function body isn't the result type". Now it compiles. The same goes for a viewpoint through a type parameter, such as `V->U` with `V: Any #read`.

## Report unneeded cases and casts on viewpoints of a type parameter with a union constraint

With `U: (A ref | None)`, a `this->A` and a `None` cover every `this->U`. A `match` with a case for each of them is complete, so it can't have an `else` or another case that never runs. This compiled before:

```pony
  fun get(): U32 =>
    match y
    | let a: this->A => 1
    | None => 2
    else
      3
    end
```

Now it fails with "match is exhaustive, the else clause is unreachable". Leave out the `else`:

```pony
  fun get(): U32 =>
    match y
    | let a: this->A => 1
    | None => 2
    end
```

If the `else` was the only place with an `error`, also remove the `?` from the method. Another case after those two fails with "match contains unreachable cases".

Without an `else`, the type of such a `match` had a `None` in it, for a value that no case takes. It doesn't anymore. If you handled that `None`, you can get an error there, and you can remove that code:

```pony
    // before
    let r = match y | let a: this->A => U32(1) | None => U32(2) end
    match r | let x: U32 => x | None => 0 end

    // after
    match y | let a: this->A => U32(1) | None => U32(2) end
```

`y as (this->A | None)` fails with "Cannot cast to subtype". Use `y` instead, and remove the `?` or the `try` that was there for the `as`.

A class can also be a subtype of more interfaces now. This `K` is an `I`, and it wasn't before:

```pony
interface I
  fun get[U: (A ref | None)](u: this->U): this->(A | None)

class K
  fun get[U: (A ref | None)](u: this->U): this->U => u
```

So a `match` on a `K` with a case for `I` can have an `else` that never runs, and `k as I` is an error for a `k` that is a `K`. And with a case for `I box` before one for `K box`, a `match` on an `Any box` that holds a `K` takes the first one now. In the same way, an `iftype` with the condition `X <: I ref` holds for `K` now.

## Fix `return` in lambdas inside constructors, behaviours and field initialisers

`ponyc` rejected some valid programs with a `return` in a lambda: a `return` with a value in a bare lambda inside a constructor or a behaviour, and any `return` in a lambda in a field initialiser or in a default argument of a class's method. This program compiles now:

```pony
class C
  let f: {(Bool): U8} val = {(q: Bool): U8 => if q then return 1 end; 2}

actor Main
  new create(env: Env) =>
    let g = @{(q: Bool): U8 => if q then return 3 end; 4}
    env.out.print(g(true).string())
```

In two places where the `return` is wrong, `ponyc` crashed. Both are errors now, "A return in a constructor or a behaviour can't return a value". The first one is the capture of a lambda. Its value is computed where you write the lambda, so this `return` returns from `create`:

```pony
class C
  new create(k: Bool) =>
    let l = {()(p = (if k then return U8(2) end)) => None}
```

The second one is a behaviour or a constructor of an object literal inside a lambda:

```pony
let l = {() =>
  object
    be go(q: Bool) => if q then return U8(1) end
  end
}
```

## Reject `return` in a default argument of a lambda or an object literal's method

A default argument isn't part of a method's body, so a `return` in one has nothing to return from. `ponyc` rejected a `return` in one for the methods of a type, but not for a lambda or for a method of an object literal. There, the `return` returned from the caller, and nothing compared its value with the result type of the caller. This program compiled and crashed when it ran, because `go` returned a `U8` where a `String` was expected:

```pony
class C
  fun go(): String =>
    let l = {(p: U8 = (if true then return U8(2) end; 3)): U8 => p}
    l().string()

actor Main
  new create(env: Env) =>
    env.out.print(C.go())
```

It's an error now, "return must occur in a method body". Compute the value without a `return`, for example with an `if` that has an `else`.

## Fix valid array literals and lambdas rejected in conditions and calls

The type that's expected for the value of an `if` also went to its condition. In this function, `c` is a `Bool`, but `[c]` had to be an `Array[U8]`, because `x` has that type:

```pony
fun first(c: Bool, a: Array[U8], b: Array[U8]) ? =>
  let x: Array[U8] = if [c](0)? then a else b end
```

The same happened in the condition of a `while` or a `repeat`, in the operand, the patterns and the guards of a `match`, in the `then` of a `try`, and for an array literal or a lambda that's called directly, such as `[a](0)?`.

It also kept a call from inferring its type arguments. You had to write `P.one[U8]` and `P.one[USize]` here:

```pony
primitive P
  fun one[A: Any val](x: A): A => x

actor Main
  new create(env: Env) =>
    P.one(if [true].contains(true) then U8(1) else U8(2) end)
    P.one([U8(1); U8(2)].size())
```

All of these compile now.

## Reject array literals and lambdas that relied on a type expected elsewhere

An array literal, a lambda or a partial application takes what it leaves out from the type that's expected for it: the type of the elements, of the parameters and of the result, and the capability. In the operand, a pattern or a guard of a `match`, in the `then` of a `try`, and when it's called directly, it could take them from the type that's expected for the whole expression. Nothing says that the two have the same type, so it doesn't any more.

Here, the elements of `[1; 2]` got their type from `x`. This is an error now:

```pony
let x: Array[U8] = match [1; 2] | let y: Array[U8] => y end
```

Write the type on the literal:

```pony
let x: Array[U8] = match [as U8: 1; 2] | let y: Array[U8] => y end
```

The capability came from there too, so a literal with all its types can also be an error. Write the capability that you need:

```pony
// Before
let x: Array[U8] val = match [as U8: 1; 2] | let y: Array[U8] val => y end
let f: {(): U8} val = match P~add(1, 2) | let y: {(): U8} val => y end

// After
let x: Array[U8] val =
  match recover val [as U8: 1; 2] end | let y: Array[U8] val => y end
let f: {(): U8} val =
  match recover val P~add(1, 2) end | let y: {(): U8} val => y end
```

For a lambda, write the types of its parameters and its result. If it captures something, write its capability after it:

```pony
// Before
let f: {(U8): U8} val = match {(y) => y + n} | let g: {(U8): U8} val => g end

// After
let f: {(U8): U8} val =
  match {(y: U8): U8 => y + n} val | let g: {(U8): U8} val => g end
```

## Fix false "this pattern can never match" errors in generic code

`ponyc` rejected some valid patterns in generic code with "this pattern can never match". For example, `Array[A]` can be a `ReadSeq[B]` when `A` and `B` are the same type, but this didn't compile:

```pony
primitive P
  fun f[A: Any val, B: Any val](x: (Array[A] val | None)): String =>
    match x
    | let y: ReadSeq[B] val => "matched"
    else
      "no match"
    end
```

It compiles now, and matches when the types are the same. The false error also came up when the type arguments were type parameters with the same class as their constraint, a type parameter behind a viewpoint such as `box->A`, recursive types, or an intersection.

## Fix matches that could crash or break reference capabilities

`ponyc` could decide that two types never overlap when they can. A generic `match` could then skip a value that it had to take. If the `match` was exhaustive, the program could crash. A `match` with a guard could also give you an `iso` and a `ref` to the same object.

These matches now work, or give a compile error if they aren't safe:

```pony
primitive P
  fun f[A: Any val, B: Any val](x: (Array[A] val | Array[B] ref)): String =>
    match x
    | let y: ReadSeq[B] ref => "ref"
    | let z: ReadSeq[A] val => "val"
    end
```

When `A` and `B` are the same type, an `Array[A] val` could reach the `ref` case. This compiled before and crashed when you called it. Now it's an error: "this capture violates capabilities".

In generic code, a value pattern such as `t`, where `t` is a `T`, could also pass a `val` object to an `eq` that takes a `ref`. The type argument's `eq` can take more types than the one that `T`'s constraint has. The `match` now only calls it for values that the constraint's `eq` takes, so a value of another type goes to the next case.

## Fix a crash when a primitive's `eq` doesn't take the primitive

A primitive can have an `eq` that takes another type. A case with such a primitive never matches the primitive itself, but `ponyc` counted it as if it did. In this program, `P` went on to the second case as a `Named`, and the program crashed:

```pony
trait val Named
  fun name(): String

primitive P
  fun eq(that: Named): Bool => this is that
  fun ne(that: Named): Bool => not eq(that)

primitive Q
  fun f(x: (P | Named)): String =>
    match x
    | P => "P"
    | let n: Named => n.name()
    end
```

Such a case no longer counts as taking the primitive, so this `match` isn't exhaustive. See "Don't count a primitive's case as exhaustive when its `eq` doesn't take the primitive" for what you need to change.

The same happened with a primitive whose `eq` has an `iftype` specialization that returns `false` for it. The `match` took the case although `eq` returned `false`, or crashed. Such a case doesn't count as taking the primitive now either. If nothing uses the value of the `match`, the program still compiles, and the case no longer runs:

```pony
primitive P[A: Any val]
  fun eq(that: Any box): Bool => this is that
  fun eq(that: Any box): Bool iftype A <: U8 => false

actor Main
  new create(env: Env) =>
    match P[U8]
    | P[U8] => env.out.print("printed before, but not now")
    end
```

A type argument can also give `eq` a parameter that isn't safe for the primitive, such as `A->Any ref` with `A` as a `ref`. If only that case takes the primitive, you get an error now, where the `match` went on to a wrong case or crashed before.

`ponyc` itself crashed when you used a primitive as a pattern and its `eq` took no argument, or more than one. Now you get the error "eq must take a single argument when pattern matching".

## Don't count a primitive's case as exhaustive when its `eq` doesn't take the primitive

A case with a primitive takes the primitive only if the primitive's `eq` accepts it. If the `eq` takes another type, the case never matched the primitive, but `ponyc` let you leave out the `else`. Now the primitive goes to the `else`. Without an `else`, the value of the `match` can be `None`, so a method that returns it may no longer compile. A `match \exhaustive\` that relies on such a case is an error.

Match on the type instead of the value:

```pony
trait val Named
  fun name(): String

primitive P
  fun eq(that: Named): Bool => this is that
  fun ne(that: Named): Bool => not eq(that)

primitive Q
  // Before
  fun f(x: (P | Named)): String =>
    match x
    | P => "P"
    | let n: Named => n.name()
    end

  // After
  fun g(x: (P | Named)): String =>
    match x
    | let p: P => "P"
    | let n: Named => n.name()
    end
```

You can also add an `else`, or give the primitive an `eq` that takes it.

## Give an error for a case that a generic type makes unsafe

A case in a generic method can be fine for one type argument and unsafe for another. `ponyc` used to leave out the unsafe case without telling you, so a value that you expected it to take went somewhere else. Now you get an error when your program uses the method with such a type argument:

```pony
class C

primitive P
  // Before: f[C val] skipped the case for every C
  fun f[A](x: (A | C ref | None)): String =>
    match x
    | let c: C ref => "C"
    else
      "else"
    end

  // After: C box is safe for a C val and for a C ref
  fun g[A](x: (A | C ref | None)): String =>
    match x
    | let c: C box => "C"
    else
      "else"
    end
```

You can also use another type argument. The same rule holds for `as`, and for a pattern type that depends on the receiver, such as `this->A`. You also get an error when a type argument such as `C iso^` makes the pattern's type `iso^` or `trn^`, because a pattern can't have such a type. Those cases never matched before.

To find out whether a value can reach the case, `ponyc` works out what the earlier cases leave. For a `match` on a large tuple where many cases each test other elements, that can be too much work. You then get the error even if no value can reach the case, and it says that the match has too many combinations of types. Split the `match` into smaller ones.

`List[Any ref]` from `collections` gives this error. It compiled before, but reading an item through a `ref` list always failed. Reading through a `box` list or a `ReadSeq` worked, and those programs don't compile now either. Use a list of a class or a union of classes instead, or an `Array[Any ref]`.

`Iter` from `itertools` gives it too, for `filter`, `take_while`, `skip_while`, `step_by`, `dedup`, `unique`, `maybe`, and `filter_map_stateful` with `Any ref`, `Any box`, or `Any tag`. Those iterators lost items, never ended, or crashed. Use `Any val`, or a union of classes.

You only see this error when you build a program that uses the method with such a type. `ponyc --pass=expr`, `pony-lsp` and `pony-lint` don't show it. If you write a library, compile a program that uses each generic method.

## Give an error when `ponyc` can't decide whether a case matches

`ponyc` stops comparing two types when the comparison doesn't come to an end. That happens with some recursive types, and with generic types that use themselves with larger and larger type arguments. Before, `ponyc` went on as if the types were different, and a `match` could miss a value. In this program, a `Grow` has everything that `HasNext` asks for, but the `match` took the `else`:

```pony
class val Wrap[X]

interface val HasNext
  fun next(): HasNext

class val Grow[X]
  fun next(): Grow[Wrap[X]] => Grow[Wrap[X]]

primitive P
  fun f[A: Any val](x: (A | None)): String =>
    match x
    | let h: HasNext => "HasNext"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[Grow[U8]](Grow[U8]))
```

Now you get an error that names the two types: "cannot decide whether Grow[U8 val] is a subtype of HasNext, and the program uses both". Here you fix it by declaring what the class provides, and the `match` then takes the first case:

```pony
class val Grow[X] is HasNext
  fun next(): Grow[Wrap[X]] => Grow[Wrap[X]]
```

There are three similar errors. One is for a single case, when the compiler can't decide whether its pattern can match a value that reaches it. One is for a `match` on a struct, when the compiler can't decide whether two struct types are the same type. The last one is for a field or a message, when the compiler can't decide how the garbage collector has to trace it. The last two only come up when a generic type is used with type arguments that differ only in a `^`, or that `ponyc` can't compare. For those, use the same type argument in each place. For the first one, use simpler types, or remove the pattern if it should never match.

## Reject some matches on a union of one generic type with different capabilities

A `match` in generic code could take a `ref` out of a `val`. This happened when a union has two members of the same generic type, one of them uses a type parameter, and another type argument is an `iso` in one member and a `tag` in the other. The same could happen for a `val` and a `tag`, and for a `trn` and a `box`. Those two types can look the same when the program runs, so `ponyc` now gives an error. Give both members the same capability:

```pony
class Pair[X, Y]

primitive P
  // Before
  fun f[A](x: (Pair[A, String tag] val | Pair[U8, String iso] ref)): String =>
    match x
    | let p: Pair[U8, String iso] ref => "iso"
    else
      "else"
    end

  // After
  fun g[A](x: (Pair[A, String tag] val | Pair[U8, String iso] val)): String =>
    match x
    | let p: Pair[U8, String iso] val => "iso"
    else
      "else"
    end
```

## Fix wrong `pony-agent-server` answers in field initialisers

In the initialiser of a field, the `scope` query of `pony-agent-server` listed the parameters and the type parameters of the type's constructors. You can't use them there. For the `first` in `let second: U64 = first`, it had `y` and `Bar` as accessible names:

```pony
class C
  let first: U64 = 2
  let second: U64 = first

  new create[Bar: Any val](y: U64) => None
```

The `inspect` query said that the initialiser is in the method `create`. Its answer now has the enclosing type, but no `method` or `receiver_cap`.

## Fix wrong names, kinds, and reasons in the `scope` query of `pony-agent-server`

Some answers of the `scope` query are different now, anywhere in a program:

- The paths of packages aren't in the list any more. They were there as names of the kind `other`.
- A method with specializations has the kind `method`. It was `other`.
- A variable that a `match` case captures has the kind `local`, and it has a type. It was `other`, and it was always accessible, also in a `recover` block where you can't use it.
- When a parameter or a local variable can't be used in a `recover` block, the reason starts with the capability of its type. For a type parameter, that capability can be a set, such as `#read`. If the type has no capability of its own, such as a union, a tuple, a viewpoint, or an alias that is written without one, the reason is now `not accessible in recover block`. Before, the reason for a union or a tuple could start with a piece of the type, such as `ref) not accessible in recover block`.

The `inspect` query has the declared type of a `match` capture now.

## Fix `pony-agent-server` listing methods that you can't call through a viewpoint

If you asked for the `type_api` of a position, the query ignored the viewpoint of the type there. In a `fun box`, a field `foo: Foo ref` has the type `this->Foo ref`, and you can only call the `box` and `tag` methods of `Foo`. The query listed its `ref` methods as callable too.

Now `callable` only has the methods that you can call through the viewpoint, and `type` includes the viewpoint. This also applies to the members of a union. If the left side of the viewpoint can be a `tag`, only behaviors are callable.

There are more changes for a query by position:

- For a union with a member that the query doesn't support, such as a type parameter, you get an error. Before, the query left that member out, and listed methods that the member might not have.
- For a local variable, the type is the one that the compiler has where you use the variable. In an `iftype`, that has the constraint from the `iftype`. In a `recover` block, it can be a `tag`.
- The `type` of a union has one pair of parentheses. It had two.

A query by type name works as before.

## Add `CompileSession.receiver_cap` to `pony_compiler`

`CompileSession` in the `pony_compiler` library has a new `fun box` method, `receiver_cap(type_ast: AST box): TokenId`. It gives you the capability that a value of a type has when you call a method on it. For a viewpoint, that's the capability that you get through it.

```pony
use "pony_compiler"

primitive ReceiverIsBox
  fun apply(session: CompileSession box, type_ast: AST box): Bool =>
    // True for `this->Foo ref`, although the capability that you see is `ref`.
    session.receiver_cap(type_ast) == TokenIds.tk_box()
```

For a type parameter, it can be a set of capabilities, such as `TokenIds.tk_cap_read()` for `A: Any #read`. The method returns `TokenIds.tk_none()` for a union, an intersection or a tuple, for a viewpoint that you can't read through, and after `dispose()`.

## Fix `pony-agent-server` calling a name inaccessible although an `iftype` makes it sendable

In a `recover` block, you can use a parameter or a local variable from outside of the block only if its type is sendable. The `scope` query of `pony-agent-server` checked that with the constraint from the type parameter's declaration, and not with the one that holds in an `iftype`. So it had `"accessible": false` for `x` here, although this compiles:

```pony
class C[A]
  fun f(x: A) =>
    iftype A <: Any val then
      let r = recover val
        x
      end
    end
```

Now the query uses the constraint that holds at the position. The `type` in the answer is still the one from the definition of the name.

## Add a scope to `CompileSession.is_sendable` in `pony_compiler`

`CompileSession.is_sendable` in the `pony_compiler` library has a new parameter, `scope: (AST box | None) = None`. If you pass a node, a type parameter has the constraint that holds there, such as the one that an `iftype` gives it. The program must be compiled to at least `PassExpr` for that. Without a scope, the method works as before.

```pony
use "pony_compiler"

primitive SendableAt
  fun apply(session: CompileSession box, type_ast: AST box, node: AST box)
    : Bool
  =>
    session.is_sendable(type_ast, node)
```

## Fix wrong answers of `pony-agent-server` and `pony-lsp` for local variables

If you declared a local variable without a type, a query of `pony-agent-server` could answer for the type that the compiler inferred, and not for the code that you wrote at the position. In this method, `inspect` gave an error for `foo`, and it said that `true` isn't in a `recover` block:

```pony
class C
  let foo: Foo ref = Foo

  fun f() =>
    let x = foo
    let y = recover val true end
```

The same happened for the last element of an array literal, such as the `foo` in `[foo]`, and for the return type of a method that you call. `inspect` could say that this type is in the method with the call. In `pony-lsp`, hover and "go to definition" didn't work at these positions.

`inspect` could also give an error for the type after `as`, such as the `Foo` in `(x as Foo).bar()`. "Go to definition" didn't work there.

The `type` that `inspect` gives for a local variable was the one from its definition. Now it's the one that the compiler has at the position. In an `iftype`, it has the constraint from there. In a `recover` block, it can be a `tag`, and it can have a `^` at the last use. The type from the definition is in `declared_type`, as before. You also get a type for a viewpoint that's written in the source, such as `this->Foo ref`.

If you use the `pony_compiler` library, `PositionIndex.find_node_at` and `Types.get_ast_type` have the same fixes.

## Fix the `scope` query of `pony-agent-server` rejecting fields that you can use in a `recover` block

In a `recover` block, the `scope` query had `"accessible": false` for every field. But you can read a field there if its type is sendable, such as `name` here:

```pony
class C
  let name: String val = "a"

  fun f(): String val =>
    recover val
      name
    end
```

In a `recover` block in a `fun val` or a `fun iso`, you can read all fields. The query has `"accessible": true` in both cases now. This is only about reading a field. The compiler can still reject an assignment to it.

For a field that you can't use, `reason` now tells you why. It starts with the capability of the field's type, such as `ref not accessible in recover block`, or it names the method, such as `a bare method has no this`. It was always `this is tag in recover block`.

## Fix the `inspect` query of `pony-agent-server` for loop variables and array literals

At the variable of a `for` loop or a `with` block, `inspect` gave an assignment that isn't in the source, with the type `_`. Now it gives the variable and its type, such as `String val` for `arg` here:

```pony
for arg in env.args.values() do
  env.out.print(arg)
end
```

The same happened at the `[` of an array literal, and at the iterators in `for (a, b) in (x.values(), y.values())`. Now `inspect` gives the type of the array and of the iterators there.

In `pony-lsp`, "go to type definition" works on these variables now. If you expand the selection from the variable of a `for`, the first step is the variable. It was the whole loop. In `with d = Foo do`, there's a step for `d` before the one for `d = Foo`.

If you use the `pony_compiler` library, `PositionIndex.find_node_at` has the same fix.

## Fix missing hover in `pony-lsp` on type names and loop variables

There was no hover on the first three characters of a type name without a capability. For a short name, that's the whole name. In `a: Foo`, there was nothing on `Foo`, and in `a: Foo ref`, there was. The same happened for the variables of a `for` loop, a `with` block and a capture list.

Now there's a hover on each character of these names. There's still none on the keyword of a declaration, such as `let`, or on a capability, such as `ref`.

Hover could also show a name that the compiler made, such as `$1$4`, for the variable of a `with` or at the `~` of a partial application. It doesn't do that there now.

## Fix missing hover in `pony-lsp` on `match` variables and type parameters

Hover showed nothing on a variable that a `match` captures, such as `z` here, and nothing on a type parameter, such as `A`:

```pony
class C[A: Stringable val]
  fun f(x: (A | None)) =>
    match x
    | let z: A => z.string()
    end
```

Now it shows `let z: A` for the variable, and `A: Stringable val` for the type parameter. In an `iftype`, it shows the constraint from there too. "Go to definition" on the type parameter after `iftype` works now.

## Fix the definition range of a narrowed type parameter in `pony-lsp`

If you went to the definition of a type parameter in an `iftype`, the range was too long. It started at the declaration and ended at the constraint in the `iftype`:

```pony
class C[A: Stringable val]
  fun f(item: A) =>
    iftype A <: String val then
      let text: A = item
    end
```

For the `A` in `let text: A`, it was all the code from `A: Stringable val` to `String val`. An editor could show all of that as a preview. Now the range is only the declaration, `A: Stringable val`.

The same is fixed for a method with an `iftype` guard, and for "go to type definition", for example on `text`. For a type parameter in a lambda, the range left out the default, such as the `= None` in `D: Any val = None`. That is fixed too.

## Fix the capability of `this` in a method that a primitive inherits

In a method that a primitive inherits from a trait, `this` was always a `val`, even if you called the method on a `box`. So a method that it called had the wrong `this->`, and an `iftype` could choose the wrong branch:

```pony
primitive Probe
  fun check[A: Any #read](): String =>
    iftype A <: String val then "val" else "box" end

trait T
  fun inherited(): String => this.which()
  fun which(): String

primitive P is T
  fun which(): String => Probe.check[this->String ref]()

actor Main
  new create(env: Env) =>
    let p: P box = P
    env.out.print(p.which())
    env.out.print(p.inherited())
```

This printed "box" and then "val". Now it prints "box" twice. In an inherited `fun box`, `this` has the capability of the receiver, as it does in a class.

Nothing changes for a method that's written in the primitive. A call on `this` there always has a `val` receiver. As `which` shows, its `this->` still has the capability of the method's own receiver.

## Fix compiler crash on calling a method on a primitive with a mutable receiver

Without the FFI, a primitive is never an `iso`, a `trn` or a `ref` when your program runs. But you can write code with such a type, for example in a `match`:

```pony
trait T

primitive P is T
  fun name(): String => "P"

class C is T

actor Main
  new create(env: Env) =>
    let t: T ref = C
    match t
    | let p: P ref => env.out.print(p.name())
    else
      env.out.print("not P")
    end
```

`ponyc` crashed on the call of `name`. Now the program compiles, and it prints "not P".

An optimized build could also reject a `\noalloc\` method of a primitive because of code that only runs for such a receiver. The same could happen for a method of an actor because of code that only runs for a `val`. Without the FFI, that code can't run, so `ponyc` skips it now.

## Fix `AST.get` in `pony_compiler` never finding a name

`AST.get` always returned `None`. It now returns the definition that the compiler finds for the name.

## Add an `AST` method to identify copied field initialisers

`AST` in the `pony_compiler` library has a new `fun box` method, `is_type_field_init(): Bool`. The compiler moves the initialiser of a class, struct or actor field out of the field and puts a copy into every constructor of the type. The method returns `true` for such a copy. If you go up from a node to find the method that it's written in, you can stop there:

```pony
use "pony_compiler"

primitive EnclosingMethod
  fun apply(node: AST box): (AST box | None) =>
    var current: AST box = node
    while not current.is_type_field_init() do
      match current.parent()
      | let parent: AST box =>
        match parent.id()
        | TokenIds.tk_fun() | TokenIds.tk_be() | TokenIds.tk_new() =>
          return parent
        end
        current = parent
      else
        return None
      end
    end
    None
```

## Fix partial constructors called through a type parameter

You couldn't call a partial constructor through a type parameter. With the `?`, `ponyc` rejected the function:

```pony
interface Maker
  new make() ?

primitive P
  fun make[B: Maker ref](): B ? => B.make()?
```

```
function signature is marked as partial but the function body cannot raise an error
```

If you removed both `?`s, the program passed type checking. `ponyc` could then crash if you used a type argument with a partial constructor.

You can now make the call, and it needs the `?`. A partial application such as `B~make()` works too, and gives you a partial lambda.

## Require a `?` on calls to a partial constructor through a type parameter

A call to a partial constructor through a type parameter is now an error without the `?`. Some programs with such a call compiled before, and they worked if no type argument had a partial constructor. Add the `?`, and handle the error or make the function partial:

```pony
interface Maker
  new make() ?

primitive P
  // Before
  fun make[B: Maker ref](): B => B.make()

  // After
  fun make[B: Maker ref](): B ? => B.make()?
```

When `ponyc` calls `create` for you, as in `B` or `B.size()`, and `create` is partial, write the call yourself: `B.create()?` or `B.create()?.size()`. A default argument can't raise an error, so `x: B = B.create()` no longer compiles when `create` is partial. Give the parameter a type with a value for the failure, as in `x: (B | None) = try B.create()? else None end`, or remove the default and pass the argument at each call.

Inside an `iftype`, the body of a lambda and the methods of an object literal use the type parameter's constraint from outside the `iftype`. If that constraint's constructor is partial, a call there needs the `?`, even when the type in the `iftype` has a constructor that isn't partial. For example:

```pony
interface MakerN
  new make()

primitive P
  // Before
  fun run[B: Maker ref]() =>
    iftype B <: MakerN ref then {() => B.make()}() end

  // After
  fun run[B: Maker ref]() ? =>
    iftype B <: MakerN ref then {() ? => B.make()?}()? end
```

A partial application follows the same rule: `B~make()` there is now a `{(): B ?}`, so you need the `?` when you call the lambda. So do the field initialisers of an object literal that is an actor. An actor's constructor can't raise an error, so put the call in a `try`.

## Fix `iftype` in a default argument used by generic code

`ponyc` could reject a valid call from a generic method or a generic class when it used a default argument with an `iftype` in it. Here the call to `run` can't raise an error, because `A` is a `Safe` there:

```pony
interface Runner
  new ref create()
  fun run() ?

interface Safe
  new ref create()
  fun run()

primitive P
  fun f[A: Runner ref](
    ran: Bool = iftype A <: Safe ref then A.create().run(); true else false end)
  =>
    None

  fun g[B: Runner ref]() => f[B]()
```

```
function signature is not marked as partial but the function body can raise an error
```

If the default called a method that only the `iftype`'s type has, `ponyc` crashed. Both are fixed.

## Fix rejection of bare methods on type parameters with a constructable constraint

You couldn't call a bare method on a type parameter, as in `A.f()`, when its constraint is an interface or trait with a constructor, even though its type argument is always a concrete type. You couldn't partially apply one, as in `A~f()` or `a~f()`, on any type parameter. The compiler reported "a bare method cannot be called on an abstract type reference" for each method of `Sides`:

```pony
trait val Shape
  new val create()
  fun @sides(): U64

class val Triangle is Shape
  new val create() => None
  fun @sides(): U64 => 3

primitive Sides[A: Shape]
  fun call(): U64 => A.sides()

  fun of_type(): U64 =>
    let f = A~sides()
    f()

  fun of_value(a: A): U64 =>
    let f = a~sides()
    f()

actor Main
  new create(env: Env) =>
    env.out.print(Sides[Triangle].call().string())
```

They now compile when you can call a constructor on the type parameter. Some calls that worked before are now errors. See "Require a constructable constraint to call a bare method on a type parameter".

## Fix rejection of partially applied bare methods on `this` and on fields

In a method that isn't `ref`, partially applying a bare method on `this` or on a field could fail with "a bare method cannot be called on an abstract type reference", even though the type was a class:

```pony
class Logger
  fun @write(): U64 => 1

class Service
  let _log: Logger = Logger

  fun @ping(): U64 => 2

  fun run(): U64 =>
    let p = this~ping()
    let w = _log~write()
    p() + w()

actor Main
  new create(env: Env) =>
    env.out.print(Service.run().string())
```

This now compiles. The same error came up for other values whose type has a viewpoint, such as `val->A`, and for partially applying a constructor through a type alias for such a type. Both of those work now too.

## Require a constructable constraint to call a bare method on a type parameter

To call a bare method on a type parameter, as in `A.f()`, you now need to be able to call a constructor on the type parameter. That depends only on the constraint in its declaration, which has to be one of these:

- one concrete type
- an interface or trait with a constructor
- another type parameter that meets this rule
- an intersection with one of these

A union doesn't meet the rule, even a union of one type with itself, such as `(Triangle val | Triangle val)`. Write the type once instead.

Narrowing the type parameter with an `iftype` expression, or with the guard of an `iftype` method specialization, doesn't count. If you narrowed it to a concrete type, call the method on that type instead.

Before:

```pony
primitive Triangle
  fun @sides(): U64 => 3

primitive Sides
  fun apply[A: Any val](): U64 =>
    iftype A <: Triangle then
      A.sides()
    else
      0
    end

actor Main
  new create(env: Env) =>
    env.out.print(Sides[Triangle]().string())
```

After:

```pony
primitive Triangle
  fun @sides(): U64 => 3

primitive Sides
  fun apply[A: Any val](): U64 =>
    iftype A <: Triangle then
      Triangle.sides()
    else
      0
    end

actor Main
  new create(env: Env) =>
    env.out.print(Sides[Triangle]().string())
```

## Fix compiler crash when taking the address of a bare method through an abstract type

The compiler could crash when a program took the address of a bare method through a trait or an interface instead of through a value:

```pony
use @register[None](callback: Pointer[None])

trait val Callback
  fun @call(): None => None

actor Main
  new create(env: Env) =>
    @register(addressof Callback.call)
```

It could also crash through a type alias for a union or an intersection, and through a type parameter whose type argument was a trait or an interface. The compiler now reports an error for these programs.

Some programs that worked before are now errors too. See "Require a concrete type or a constructable constraint to take the address of a bare method on a type".

## Require a concrete type or a constructable constraint to take the address of a bare method on a type

In `addressof T.f`, where `f` is a bare method, `T` now needs to be a class, actor, primitive or struct, or a type parameter that you can call a constructor on. You can call a constructor on a type parameter only if the constraint in its declaration is one of these:

- one concrete type
- an interface or trait with a constructor
- another type parameter that meets this rule
- an intersection with one of these

For `addressof`, a type parameter also has to meet the rule in "Fix `addressof` passing C a function with the wrong signature", so an interface or trait with a constructor isn't enough by itself.

A union doesn't meet the rule, even a union of one type with itself, such as `(Make val | Make val)`. Narrowing the type parameter with an `iftype` expression, or with the guard of an `iftype` method specialization, doesn't count.

This rule doesn't apply to `addressof a.f`, where `a` is a value. If the type of `a` is a type parameter, see "Fix `addressof` passing C a function with the wrong signature".

A trait, an interface, or a type alias for an abstract type was accepted when the program used exactly one type that implements it. Name that type instead.

Before:

```pony
use @register[None](callback: Pointer[None])

trait val Callback
  fun @call(): None => None

primitive OnEvent is Callback

actor Main
  new create(env: Env) =>
    let c: Callback = OnEvent
    @register(addressof Callback.call)
```

After:

```pony
use @register[None](callback: Pointer[None])

trait val Callback
  fun @call(): None => None

primitive OnEvent is Callback

actor Main
  new create(env: Env) =>
    let c: Callback = OnEvent
    @register(addressof OnEvent.call)
```

A type parameter was accepted when its type argument was a concrete type. If its constraint doesn't meet the rule, pass a value whose type isn't a type parameter and take the address through the value.

Before:

```pony
use @register[None](callback: Pointer[None])

trait val Callback
  fun @call(): None => None

primitive OnEvent is Callback

primitive Registry
  fun add[A: Callback]() =>
    @register(addressof A.call)

actor Main
  new create(env: Env) =>
    Registry.add[OnEvent]()
```

After:

```pony
use @register[None](callback: Pointer[None])

trait val Callback
  fun @call(): None => None

primitive OnEvent is Callback

primitive Registry
  fun add(callback: Callback) =>
    @register(addressof callback.call)

actor Main
  new create(env: Env) =>
    Registry.add(OnEvent)
```

If you narrowed the type parameter to a concrete type, name that type instead. If you narrowed it to an interface or trait, there is no type to name, so take the address through a value whose type isn't a type parameter.

Before:

```pony
use @register[None](callback: Pointer[None])

primitive OnEvent
  fun @call(): None => None

primitive Registry
  fun add[A: Any val]() =>
    iftype A <: OnEvent then
      @register(addressof A.call)
    end

actor Main
  new create(env: Env) =>
    Registry.add[OnEvent]()
```

After:

```pony
use @register[None](callback: Pointer[None])

primitive OnEvent
  fun @call(): None => None

primitive Registry
  fun add[A: Any val]() =>
    iftype A <: OnEvent then
      @register(addressof OnEvent.call)
    end

actor Main
  new create(env: Env) =>
    Registry.add[OnEvent]()
```

## Fix false errors for an error point in an assignment that consumes a field

An assignment that consumes a field and assigns it again could fail with "can't reassign to a consumed field in an expression if there is a partial call involved" because of an error point (`error`, a call with `?`, or `as`) whose error never leaves the assignment while the field is consumed. The programs below now compile.

An error before the `consume`, or on a branch that doesn't consume the field:

```pony
class iso C

actor Main
  var c: C

  new create(env: Env) =>
    c = C
    var x: (C | None) = None
    try
      c = if true then error else consume c end
      c = (x as C; consume c)
    end
```

An error in a tuple target after the field's own target, which runs after the assignment writes the field:

```pony
class Holder
  var d: String iso = recover iso String end

primitive P
  fun apply(s: String iso): String iso^ => consume s
  fun h(): Holder ref ? => error

class C
  var c: String iso = recover iso String end

  fun ref m() ? =>
    (c, P.h()?.d) = (P(consume c), recover iso String end)
```

An error in an assignment inside the right side, when a `try` inside the right side catches it:

```pony
primitive Q
  fun partial(): U32 ? => error

class Foo
  var c: String iso = recover String end

  fun ref test() =>
    c = (try var x: U32 = Q.partial()? end; consume c)
```

## Change how `ponyc` reports errors for consumed fields

When an error leaves an assignment while a field that the assignment consumes is still consumed, `ponyc` now reports "this error leaves the assignment to 's' while 's' is consumed". Before, it reported "can't reassign to a consumed field in an expression if there is a partial call involved" at the assignment's `=`. The new error is at the error point, or at the `try` or `with` whose `then` clause or `dispose()` call the error runs on its way out. A `try` without a `then` clause runs nothing, so it doesn't change the position. Info lines show the assignment and the consume.

At a `try` or `with`, the message is "an error that passes through the then clause of this try leaves the assignment to 's' while 's' is consumed" or "an error that passes through the dispose() call of this with leaves …". At most three more Info lines show the error points that reach the `then` clause or the `dispose()` call with the field consumed: "this error reaches the then clause with 's' consumed". If more than three error points reach it, the third line counts the rest: "this error and 2 others reach the then clause with 's' consumed".

```pony
primitive P
  fun apply(s: String iso) => None
  fun f(): U8 ? => error

class C
  var s: String iso = recover iso String end

  fun ref m() ? =>
    s = (P(consume s); P.f()?; recover iso String end)
```

Before:

```
main.pony:9:7: can't reassign to a consumed field in an expression if there is a partial call involved
    s = (P(consume s); P.f()?; recover iso String end)
      ^
```

Now:

```
main.pony:9:29: this error leaves the assignment to 's' while 's' is consumed
    s = (P(consume s); P.f()?; recover iso String end)
                            ^
    Info:
    main.pony:9:7: the assignment to 's' is here
        s = (P(consume s); P.f()?; recover iso String end)
          ^
    main.pony:9:12: 's' is consumed here
        s = (P(consume s); P.f()?; recover iso String end)
               ^
```

A `return` in a constructor that leaves such an assignment while a field of `this` is consumed now gets "this return leaves the assignment to 's' while 's' is consumed", with the same Info lines. If the `return` runs a `then` clause or a `dispose()` call inside the assignment on its way out, the error is at that `try` or `with`, and it says "a return that passes through the then clause of this try leaves …" or "a return that passes through the dispose() call of this with leaves …". Before, the `return` got "all fields must be defined before constructor returns", or compiled when the `then` clause consumed the field. A `return` that also leaves a field unassigned on some path gets both errors. That field can be the consumed field itself.

For a field, `ponyc` no longer reports "the left side is consumed but its value is used" beside "can't use a consumed local or field in an expression", and the second error now has an Info line at the consume. `ponyc` now checks consumed fields after type checking, as it does for locals. For a field, a type error now hides "can't use a consumed local or field in an expression" and "identifier 's' is consumed when the loop exits" until you fix it, and `ponyc --pass=expr` and `pony-lint` don't report them.

## Restrict intersection types to traits and interfaces with the same capability

An intersection type can now combine only traits and interfaces, and every member must have the same reference capability and ephemerality. `ponyc` used to accept other intersection types, and some programs that used them crashed, gave wrong results, or could change an object that another reference held as a `val`.

A class, primitive, actor, tuple, union, or type parameter can't be a member any more:

```pony
class Foo is Stringable
  fun string(): String iso^ => "foo".clone()

actor Main
  new create(env: Env) =>
    let foo: (Foo val & Stringable val) = recover Foo end
    env.out.print(foo.string())
```

A class that already provides the trait or interface doesn't need the intersection. Use the class by itself:

```pony
class Foo is Stringable
  fun string(): String iso^ => "foo".clone()

actor Main
  new create(env: Env) =>
    let foo: Foo val = recover Foo end
    env.out.print(foo.string())
```

Members with different capabilities are rejected too:

```pony
trait Named
  fun name(): String

trait Sized
  fun size(): USize

primitive Show
  fun apply(x: (Named val & Sized box)): String =>
    x.name() + " " + x.size().string()
```

Give every member the same capability:

```pony
trait Named
  fun name(): String

trait Sized
  fun size(): USize

primitive Show
  fun apply(x: (Named val & Sized val)): String =>
    x.name() + " " + x.size().string()
```

A member written without a capability gets its type's default, so an intersection can mix capabilities without showing any. `Hashable` defaults to `ref` and `Stringable` defaults to `box`, so `(Hashable & Stringable)` is an error. Write `(Hashable box & Stringable box)`.

An `&` in the constraint of a type parameter or in the condition of an `iftype` combines constraints. It isn't an intersection type, so it can still combine classes, primitives, actors, unions and type parameters, and members with different capabilities. The list of types that a class provides hasn't changed.

To accept a value that must fit both a type parameter and another type, put both in the constraint of a type parameter. Replace this:

```pony
class Box[A: Any val]
  fun show(x: (A & Stringable val)): String => x.string()
```

with this:

```pony
class Box[A: Any val]
  fun show[B: (A & Stringable val) = A](x: B): String => x.string()
```

`Box` still accepts a type argument that isn't `Stringable`, and `x` can still be used as an `A`.

Some valid programs that combine a union with `&` in the condition of an `iftype`, or that use a generic type alias for a lambda type with an intersection of the alias's type parameters, no longer compile. Issue #8227 has examples and tracks accepting them again.

In the `http_client` package, the `Version` type alias is now `(HTTP10 | HTTP11)`. It holds the same two values as before.

## Fix `_final` methods that could send a message through a type parameter

A `_final` method can't create actors or send messages. `ponyc` missed a call that sends a message when it was made on a type parameter whose constraint combines a trait and a class, with the trait first. It checked the trait's version of the method instead of the class's, which is the one that runs. This program compiled:

```pony
actor Counter
  be ping() => None

trait val Greeter
  fun greet(c: Counter) => None

class val Host is Greeter
  new val create() => None
  fun greet(c: Counter) => c.ping()

actor Holder[A: (Greeter val & Host val)]
  let _host: A
  let _counter: Counter

  new create(host: A, counter: Counter) =>
    _host = host
    _counter = counter

  fun _final() =>
    _host.greet(_counter)

actor Main
  new create(env: Env) =>
    Holder[Host](Host, Counter)
```

`ponyc` now checks the class's method, so it reports `_final cannot create actors or send messages`. The order of the types in the constraint doesn't matter.

## Fix compiler crashes when a type parameter that needs a concrete type gets another type

A type parameter that you can call a constructor on, such as `A: Make val` below, needs a concrete type argument: a class, an actor or a primitive. `ponyc` accepted some programs that gave it another type, or that called a constructor on a type parameter that can be a union, and then crashed. It now reports an error for these programs.

For example, `ponyc` crashed on this program:

```pony
interface val Make
  new val create()

class Maker[A: Make val]
  fun make(): A => A.create()

class Wrapper[A: Any val]
  fun make(): Any val =>
    iftype A <: Make val then
      Maker[A].make()
    else
      None
    end

actor Main
  new create(env: Env) =>
    Wrapper[Make val].make()
```

Some programs that worked before are now errors too. See "Require a constructable constraint to call a constructor on a type parameter" and "Require methods to agree on whether a type parameter needs a concrete type argument".

## Fix rejection of valid type arguments for generic methods of a generic type

When a generic type was given an interface or trait that has a constructor, some of its generic methods couldn't be called. `ponyc` reported "a constructable constraint can only be fulfilled by a concrete type argument", even though the method's own declaration doesn't need a concrete type. For example, `chop` failed on an array of such an interface. This program now compiles:

```pony
interface val Make
  new val create()

actor Main
  new create(env: Env) =>
    let a = recover iso Array[Make val] end
    (let left, let right) = (consume a).chop(1)
```

## Fix compiler crash when calling a generic method on an intersection type

`ponyc` crashed when you called a generic method on an intersection, such as `(T1 & T2)`, when one member's method needs a concrete type argument, another member's doesn't, and the type argument isn't concrete. The crash needed another type in the program that provides only the member that needs a concrete type. This program now compiles:

```pony
interface val Make
  new val create()

trait val T1
  fun f[A: Any val]()

trait val T2
  fun f[A: Make val]() => A.create()

class val OnlyT2 is T2
  new val create() => None

class val Both is (T1 & T2)
  new val create() => None
  fun f[A: Any val]() => None

actor Main
  new create(env: Env) =>
    let only: T2 = OnlyT2
    let both: (T1 & T2) = Both
    both.f[Make val]()
```

## Fix compiler crash when a union type argument is one type written two ways

`ponyc` crashed when a method called a constructor on its type parameter and the type argument was a union of one type, written in two different ways. In this program, `W[(P1 | P2)]` and `W[(P2 | P1)]` are the same type, so `(Y | Z)` is that one type. It now compiles and prints `C`:

```pony
primitive P1
primitive P2

class val W[Z: Any val]
  new val create() => None

trait M[X: Any val]
  fun g[A: X](): String

class C is M[W[(P1 | P2)]]
  new create() => None
  fun g[A: W[(P1 | P2)]](): String =>
    A.create()
    "C"

actor Main
  new create(env: Env) =>
    env.out.print(call[W[(P1 | P2)], W[(P1 | P2)], W[(P2 | P1)]](C))

  fun call[X: Any val, Y: X, Z: X](m: M[X]): String =>
    m.g[(Y | Z)]()
```

## Require a constructable constraint to call a constructor on a type parameter

You can call a constructor on a type parameter only if the constraint in its declaration is one of these:

- one concrete type
- an interface or trait with a constructor
- another type parameter that meets this rule
- an intersection with one of these

A union doesn't meet the rule, even a union of one type with itself, such as `(Make val | Make val)`. Constraints such as `(Real[A] val & Number)` still do.

Narrowing the type parameter with an `iftype` expression, or with the guard of an `iftype` method specialization, no longer makes a constructor call possible.

The same rule applies when you pass a type parameter as a type argument that must be concrete, whether you write the type argument or the compiler infers it. For example, inside `iftype B <: U8`, write `Inc[U8](b)` instead of `Inc[B](b)` for `class Inc[X: U8]`.

If you narrowed to a concrete type, name that type instead.

Before:

```pony
primitive Zero
  fun apply[A: (U8 | String)](a: A): String =>
    iftype A <: U8 then
      A(0).string()
    else
      "none"
    end
```

After:

```pony
primitive Zero
  fun apply[A: (U8 | String)](a: A): String =>
    iftype A <: U8 then
      U8(0).string()
    else
      "none"
    end
```

If you narrowed to an interface or trait, there is no type to name. Put the interface or trait in the type parameter's declaration, or pass in an object or a function that makes the value.

## Require methods to agree on whether a type parameter needs a concrete type argument

A method can't implement a trait or interface method if it needs a concrete type argument and the trait's or interface's method also accepts others. The same applies when a type gets one method from two traits and only one of them needs a concrete type argument. A method and its `iftype` specializations must both need a concrete type argument, or neither can.

When you call a generic method on a union, the type argument has to suit every member's method. If one member's method needs a concrete type argument, the call has to pass one.

To fix a specialization, give its type parameter the same constraint as the method without a guard. For `fun f[A: X](a: A): A`, write `fun f[A: X](a: A): A iftype X <: U8`, not `fun f[A: U8](a: A): A iftype X <: U8`.

Filling in a trait's type argument doesn't make its method need a concrete type argument. Below, `Factory[Make val]` still accepts `Make val` for `A`, so `Fresh` can't implement it. If the filled-in constraint leaves only one concrete type, as in `Factory[U8]`, a method that declares `A: U8` is still accepted.

Before:

```pony
interface val Make
  new val create()

trait Factory[X: Any val]
  fun make[A: X](a: A): A

class Fresh is Factory[Make val]
  fun make[A: Make val](a: A): A => A.create()
```

After:

```pony
interface val Make
  new val create()

trait Factory
  fun make[A: Make val](a: A): A

class Fresh is Factory
  fun make[A: Make val](a: A): A => A.create()
```

A lambda type written through a type alias follows the same rule. With `type Lam[Z: Any val] is {[Y: Z](Y): Y} val`, `Lam[Make val]` accepts `Make val` for `Y`, so a lambda that declares `Y: Make val` no longer fits it. Write the lambda type without the alias instead: `{[Y: Make val](Y): Y} val`.

These rules also change what some programs do without a compile error. A type that no longer implements an interface also no longer matches it, so a `match` or an `iftype` that tests for that interface can take another branch than before.

## Fix rejected `iftype` expressions whose branches each fit the declared type

When the value of an `iftype` goes directly to a variable, a field, a method or lambda parameter, or a method result with a declared type, each branch only has to fit the declared type. `ponyc` rejected some programs where each branch does. These programs now compile.

A constructor call in a branch, where the same call without the `iftype` compiles:

```pony
class Foo
  new create() => None

class G[A: Any #read]
  fun go() =>
    let x: Foo val = iftype A <: U8 then Foo else Foo end

actor Main
  new create(env: Env) =>
    G[U8].go()
```

Pointers to different types that go to one pointer type:

```pony
class G[A: Any #read]
  fun go(p: Pointer[U8] val, q: Pointer[A] val) =>
    let x: Pointer[A] val = iftype A <: U8 then p else q end

actor Main
  new create(env: Env) =>
    G[U8].go(Pointer[U8], Pointer[U8])
```

Pointers that go to a `Pointer[None]` parameter of a bare function or bare lambda:

```pony
class G[A: Any #read]
  fun go(p: Pointer[U8] val): Bool =>
    let is_null = @{(q: Pointer[None] val): Bool => q.is_null()}
    is_null(iftype A <: U8 then p else Pointer[None] end)

actor Main
  new create(env: Env) =>
    G[U8].go(Pointer[U8])
```

An argument of a call on an `iso` or `trn` object, or a value assigned to one of its fields, where each branch is safe to store there but a value of the declared type isn't. The same applies to an argument of a call inside a `recover` expression on an object from outside it, and to an argument of a constructor call whose result `ponyc` recovers:

```pony
class Bar[A: Any #read]
  fun ref put(x: Array[A] box) => None

class G[A: Any #read]
  fun go(b: Bar[A] iso, p: Array[U8] val, q: Array[A] val) =>
    b.put(iftype A <: U8 then p else q end)

actor Main
  new create(env: Env) =>
    G[U8].go(recover Bar[U8] end, recover Array[U8] end, recover Array[U8] end)
```

## Restrict the arguments that a `Pointer[None]` parameter of a bare function or bare lambda accepts

A call to a bare function or a bare lambda accepted any pointer for a `Pointer[None]` parameter, whatever its reference capability was. A program could turn a `box` pointer into an `iso` one without using FFI. The call also accepted a `NullablePointer`, and it accepted a `USize` but passed the address of a new object instead of the number.

`ponyc` now accepts a `Pointer[A]` for a `Pointer[None]` parameter only when its reference capability fits the parameter's, as for any other argument. It rejects a `USize` and a `NullablePointer`. A parameter type that gives `None` a capability other than `val`, such as `Pointer[None box]`, no longer accepts pointers to other types. Write `Pointer[None]` instead. Calls to C functions haven't changed.

Before:

```pony
struct S

actor Main
  new create(env: Env) =>
    let address = @{(p: Pointer[None]): USize => p.usize()}
    let is_null = @{(p: Pointer[None]): Bool => p.is_null()}
    let data: Pointer[U8] box = Pointer[U8]

    address(data)
    address(USize(4660))
    is_null(NullablePointer[S](S))
```

After:

```pony
struct S

actor Main
  new create(env: Env) =>
    // A function that only needs the address can take a `tag`.
    let address = @{(p: Pointer[None] tag): USize => p.usize()}
    // A function that needs a number takes a `USize`.
    let number = @{(n: USize): USize => n}
    // A function that needs a `NullablePointer` takes one.
    let is_null = @{(p: NullablePointer[S]): Bool => p.is_none()}
    let data: Pointer[U8] box = Pointer[U8]

    address(data)
    number(USize(4660))
    is_null(NullablePointer[S](S))
```

## Fix false errors for a consumed variable that is assigned again before it is used

`ponyc` rejected some valid programs that consume a variable and assign it again before any code uses it. These programs now compile.

A consume in an `if` or `elseif` condition or in a `match` operand, when every branch assigns the variable again:

```pony
class K

primitive Sink
  fun apply(k: K iso): Bool => true

actor Main
  new create(env: Env) =>
    var k: K iso = K
    if Sink(consume k) then
      k = K
    else
      k = K
    end
    Sink(consume k)
```

A consume in the body of a `try` inside a loop, when the `else` clause assigns the variable again, and a consume in a loop inside a `try`, when the loop assigns the variable again. Before, these failed with "can't reassign to a consumed identifier in a try expression unless it is reassigned in the same expression":

```pony
actor Main
  var keep: String val = ""

  new create(env: Env) =>
    let a: Array[U8] = [1]
    var x: String iso = recover String end
    var n: USize = 0
    while n < 3 do
      n = n + 1
      try
        keep = consume x
        a(0)?
        x = recover String end
      else
        x = recover String end
      end
    end
    x.append("ok")
```

A `break` or `continue` whose own branch assigns the variable again before the jump:

```pony
class K

primitive Sink
  fun apply(k: K iso) => None

actor Main
  new create(env: Env) =>
    var k: K iso = K
    var n: USize = 0
    while n < 3 do
      n = n + 1
      Sink(consume k)
      if n == 2 then
        k = K
        continue
      end
      k = K
    end
    Sink(consume k)
```

An `error` that leaves a loop with the variable consumed, when the code that the error reaches assigns the variable again:

```pony
class K

primitive Sink
  fun apply(k: K iso) => None

actor Main
  new create(env: Env) =>
    var k: K iso = K
    try
      while env.args.size() > 1 do
        Sink(consume k)
        error
      end
    else
      k = K
    end
    Sink(consume k)
```

## Change how `ponyc` reports consumed variables

The condition and the body of a loop must assign again each field that they consume, and each variable declared outside them that they consume, before they end and before a `break` or `continue` leaves them. For a local, a parameter, a field, a `match` capture or `this` that breaks this rule, `ponyc` now reports the error where the condition or body ends or a jump leaves it: at the `break` or `continue`, or at the loop's keyword (`while`, `repeat` or `for`) when the condition or body ends. An Info line shows the consume. Before, the error for a local, a parameter, a field of `this` or a `match` capture consumed in a `while` or `repeat` body was at the jump or at the body's first expression (at the end of a `for` loop's body, the error was already at `for`), and the Info line showed the declaration of the variable or field.

```pony
class K

primitive Sink
  fun apply(k: K iso) => None

actor Main
  new create(env: Env) =>
    var k: K iso = K
    Sink(consume k)
    var n: USize = 0
    while n < 3 do
      n = n + 1
      k = K
      Sink(consume k)
    end
    k = K
```

Before:

```
main.pony:12:7: identifier 'k' is consumed when the loop exits
      n = n + 1
      ^
    Info:
    main.pony:8:5: consumed identifier is defined here
        var k: K iso = K
        ^
```

Now:

```
main.pony:11:5: identifier 'k' is consumed when the loop exits
    while n < 3 do
    ^
    Info:
    main.pony:14:12: 'k' is consumed here
          Sink(consume k)
               ^
```

The errors "can't use a consumed local or field in an expression" for a local, a parameter or a `match` capture, and "can't use a consumed 'this' in an expression", also get an Info line that shows the consume. When the consume is automatic because a `fun` returns the variable, the Info line says "'k' is consumed automatically here because it is returned".

`ponyc` now checks consumed locals, parameters, `match` captures and `this` after type checking. A type error now hides these errors until you fix it, and `ponyc --pass=expr` and `pony-lint` don't report them. The follow-on errors "consume must take 'this', a local, or a parameter" and "left side must be something that can be assigned to" no longer appear after a consumed local.

When a consumed local, parameter, `match` capture or `this` is used where its type doesn't fit, `ponyc` now reports the type error instead of "can't use a consumed local or field in an expression" (or "can't use a consumed 'this' in an expression"). The type error can have the hint "Perhaps you meant to consume this variable". When it has this hint, `ponyc` can add an Info line at the variable. It adds the Info line when three things hold: the variable is an argument, the right side of an assignment, an element of a tuple or an array literal, the receiver of a method call, the operand of a `match` or the value of a `recover`; its type is one that a consume can change (such as `iso` or `trn`); and `ponyc` finds that it may already have been consumed. The Info line says "'k' may already have been consumed; if it isn't, perhaps you meant to consume it". This Info line replaces the hint, unless another value in the same expression could also need a consume.

```pony
class K

primitive Sink
  fun apply(k: K iso) => None

actor Main
  new create(env: Env) =>
    let k: K iso = K
    Sink(consume k)
    Sink(k)
```

Before:

```
main.pony:10:10: can't use a consumed local or field in an expression
    Sink(k)
         ^
```

Now:

```
main.pony:10:10: argument not assignable to parameter
    Sink(k)
         ^
    Info:
    main.pony:10:10: argument type is K iso
        Sink(k)
             ^
    main.pony:4:13: parameter type requires K iso^
      fun apply(k: K iso) => None
                ^
    main.pony:10:10: 'k' may already have been consumed; if it isn't, perhaps you meant to consume it
        Sink(k)
             ^
    main.pony:8:12: K iso is not a subtype of K iso^: iso is not a subcap of iso^
        let k: K iso = K
               ^
```

For a local, a parameter or a `match` capture, `ponyc` reports "can't use a consumed local or field in an expression" only when the program has no type error. For `this`, the same holds for "can't use a consumed 'this' in an expression".

## Fix aliasing a viewpoint-adapted value keeping its `iso` or `trn`

Aliasing a value whose type is a viewpoint, such as a field read `c.item` with the type `Cell[A] iso->A`, changed only the type's right side. For a `ref` `A`, `iso->(A!)` is still an `iso`, so a program could keep an `iso` alias of an object it no longer owned. This compiled, and the last line changed a `Counter` that another actor owned:

```pony
class Counter
  var n: U64 = 0
  var other: (Counter ref | None) = None
  fun ref inc() => n = n + 1
  fun ref link(c: Counter ref) => c.other = this

class Cell[A: Counter ref]
  var item: A
  new create(a: A) => item = a

actor Other[A: Counter ref]
  be take(c: Cell[A] iso) => c.item.inc()

primitive Example
  fun f[A: Counter ref](c: Cell[A] iso, o: Other[A]) =>
    let x = c.item
    o.take(consume c)
    x.inc()
```

Aliasing, consuming, recovering and chaining now act on what the viewpoint gives as a whole. `x` is the alias of an `iso`, a `tag`, so `x.inc()` is an error. A field read through a live `iso` or `trn`, such as `c.item`, also can't be assigned to a local with a written viewpoint type such as `iso->A`, or passed for a parameter of that type.

`V[A]!` with `type V[A] is iso->A`, and `B!` for a type argument `B` that is a viewpoint, are also the alias of the whole viewpoint. This compiled, and sent the `Counter` that `c` still held:

```pony
type V[A: Counter ref] is iso->A

actor Sink[A: Counter ref]
  be take(x: V[A]) => None

primitive Example
  fun f[A: Counter ref](y: V[A]!, s: Sink[A]) =>
    s.take(consume y)

  fun g[A: Counter ref](c: Cell[A] iso, s: Sink[A]) =>
    f[A](c.item, s)
    c.item.inc()
```

Consuming `y` now gives a `tag`, so `s.take(consume y)` is an error.

A chain with `.>` through a method that can keep an alias of the receiver now gives the type of that alias. This compiled, and sent the `Counter` that `keep` still pointed to:

```pony
actor Taker[A: Counter ref]
  be take(a: iso->A) => None

primitive Example
  fun f[A: Counter ref](h: Cell[A] iso, keep: Counter ref, t: Taker[A]) =>
    t.take((consume h).item.>link(keep))
```

`(consume h).item.>link(keep)` is now an `A ref`, so it can't be sent.

A binding with a written type such as `iso->A` now owns its value, so these compile:

```pony
primitive Example
  fun take[A: Counter ref](y: iso->A): Counter ref =>
    consume ref y

  fun chain[A: Counter ref](y: iso->A): A ref =>
    (consume y).>inc()
```

Error messages print the type of `x` in the first example as `(Cell[A ref] iso->A ref)!`. Pony has no syntax for `!` directly on a viewpoint.

## Untyped locals bound to a read through a consumed `iso` or `trn` get the read's capability in generic code

A local without a written type that was bound to a field read through a consumed `iso` or `trn` could be copied and used where a `val` is needed when the field's type was a type parameter constrained to `trn`, or to a union such as `(Any val | Q ref)`. Concrete code gives such a local the capability of the read, such as an `iso`, and generic code now does the same. Code that uses the local, or a copy of it, where a `val` is needed no longer compiles. Before:

```pony
class Q
class Cell[A]
  var item: A
  new create(a: A) => item = consume a

primitive Example
  fun f[A: Q trn](h: Cell[A] iso): (val->A, val->A) =>
    let x = (consume h).item
    let y = x
    (x, y)
```

After:

```pony
primitive Example
  fun f[A: Q trn](h: Cell[A] iso): (val->A, val->A) =>
    let x: val->A = (consume h).item
    let y = x
    (x, y)
```

## Fix a compiler crash with more than 32 nested `iftype` expressions

The compiler could crash on a `return` inside the `then` branches of more than 32 nested `iftype` expressions when the returned value didn't match the return type without the `iftype` conditions. The compiler now accepts that `return` when the conditions make the value match, and reports "returned value isn't the return type" otherwise.

## Fix returning an `iso` or `trn` local from inside a `return` value

The compiler consumes an `iso` or `trn` local automatically when the local is what a function returns. It did that for a local that is the function's final expression or a branch of it, such as a branch of an `if`, and for `return x`, but not for a local inside a `return` value, such as a branch of `return if ...` or an element of `return (x, y)`. Those got "returned value isn't the return type":

```pony
primitive P
  fun pick(c: Bool, x: String iso, y: String iso): String iso^ =>
    if c then return if c then x else y end end
    recover String end

  fun pair(c: Bool, x: String iso, y: String iso): (String iso^, String iso^) =>
    if c then return (x, y) end
    (recover String end, recover String end)
```

These now compile.

## Reject a use of a local after the compiler consumes it automatically

When a function returns a local whose type loses capability when aliased, such as an `iso` or `trn` local, or one whose type is a type parameter or viewpoint that can be `iso` or `trn`, the compiler consumes it automatically. That automatic consume now counts as a `consume` at that point in evaluation order, so a later use of the local in the same expression is an error, as it would be after a written `consume`. Before, this compiled and returned the same `String iso` twice:

```pony
primitive P
  fun dup(x: String iso): (String iso^, String iso^) =>
    (x, x)
```

It now gets "can't use a consumed local or field in an expression" at the second `x`. The same holds for a local whose type is a type parameter: `fun dup[A](x: A): (A^, A^) => (x, x)` returned one `String iso` twice when called as `dup[String iso]`, and it is now rejected too.

The same error applies in a `try`. In its `then` clause, a use of the local is an error when the `try` body or `else` clause returns the local, or ends with it and the `try` is the function's result. In its `else` clause, a use of the local is an error when the `try` body ends with a tuple that holds the local, the `try` is the function's result, and a later element of that tuple raises an error.

A loop that is the function's result, and whose body ends with a local declared outside the loop, now gets "identifier 'x' is consumed when the loop exits", as it would with a written `consume x` at the end of the body. Before, this compiled:

```pony
primitive P
  fun last(c: Bool, x: String iso): (String iso^ | None) =>
    while c do x end
```

Return the local after the loop instead of from its body:

```pony
primitive P
  fun last(c: Bool, x: String iso): (String iso^ | None) =>
    while c do None end
    x
```

The automatic consume depends on the local's type, not on the return type, so this is also an error:

```pony
primitive P
  fun shared(x: String iso): (String val, String val) =>
    (x, x)
```

Consume the local into a `val` first:

```pony
primitive P
  fun shared(x: String iso): (String val, String val) =>
    let v: String val = consume x
    (v, v)
```

## Fix `Directory` operations bypassing the directory descriptor on Linux and the BSDs

On Linux and the BSDs, `Directory` methods (`open`, `mkdir`, `create_file`, `open_file`, `infoat`, `chmodat`, `chownat`, `set_time_at`, `touchat`, `symlink`, and `rename`) did not convert their `String` path arguments to cleaned paths relative to the directory before resolving them. When given an absolute path inside the directory, these methods bypassed the open directory descriptor, breaking FreeBSD Capsicum capability inheritance and failing if the directory moved while open. Operations such as `open("")`, `infoat("")`, and `chmodat("")` failed on an empty path `""` instead of resolving the directory itself. When given a path with `..` after a symlink (such as `"a/link/.."`), path validation accepted the path by text and the operating system then followed the symlink outside the directory hierarchy. These `Directory` methods on Linux and the BSDs now resolve through the directory descriptor using a cleaned relative path.

## Fix `Path.rel` returning an empty string for network volume roots

`Path.rel("//h/s", "//h/s/")` and `Path.rel("//h/s/", "//h/s")` returned `""` instead of `"."`. For `Path.rel("//h/s", "//h/s/")`, that broke the documented `Path.join(to, Path.rel(to, target)) == Path.clean(target)` contract. Both calls now return `"."`.

## `Directory` methods clean paths by text on Linux and the BSDs

On Linux and the BSDs, `Directory` methods (`open`, `mkdir`, `create_file`, `open_file`, `infoat`, `chmodat`, `chownat`, `set_time_at`, `touchat`, `symlink`, and `rename`) now clean their `String` path arguments by text before calling the operating system, matching macOS, Windows, and `Directory.remove`. The methods strip trailing slashes and resolve `..` against the preceding path component by text without following symlinks or checking intermediate components on disk.

```pony
// `link` is a symlink to another directory; `a` is a directory with no `missing` entry.
let dir = Directory(d)?

dir.infoat("link/")?
// Before, on Linux and the BSDs: followed `link` and reported the target directory.
// Now: strips the trailing slash and reports `link` itself.

dir.open("a/missing/..")?
// Before, on Linux and the BSDs: raised an error because `missing` does not exist.
// Now: cleans the path to `a` and opens `a`.
```

## Fix false errors for an exhaustive `match` whose cases all jump away

A `match` that covers every case without an `else` wasn't treated as exhaustive when every case jumps away with `return`, `break`, `continue` or `error`. The compiler added an implicit `else None` path, so a local assigned in every case before the jump was "not assigned a value in all code paths":

```pony
primitive A
primitive B

actor Main
  new create(env: Env) => f(A)

  fun f(v: (A | B)) =>
    var x: U8
    match v
    | A => x = 1; return
    | B => x = 2; return
    end
```

This now compiles: the `match` jumps away. A variable consumed before such a `match`, in an `if` branch that the `match` ends, no longer gets "can't use a consumed local or field in an expression" when code after the `if` uses it. The same fix applies to a constructor that assigns a field in every case, which got "field left undefined in constructor", to a function whose body ends with such a `match`, which got "function body isn't the result type", and to such a `match` marked `\exhaustive\`, which got "match marked \exhaustive\ is not exhaustive".

An `if`, `try`, `match` or loop whose branch or loop body ends with such a `match` no longer has `None` in its type, so `let x: U8 = if c then match v | A => return 1 | B => return 2 end else 3 end` no longer gets "right side must be a subtype of left side".

## Reject code that can't run after an exhaustive `match` whose cases all jump away

Such a `match` now jumps away, so the compiler reports code after it as "unreachable code", including a `None` written after it at the end of a function that returns `None`. An `else` clause on such a `match` gets "match is exhaustive, the else clause is unreachable", a repeated case gets "match contains unreachable cases", and a `then` clause that ends with such a `match` gets "then clause always terminates the function". These programs compiled before. Delete the code that can't run, and move the jump out of a `then` clause.

Such a `match` where a value is needed, for example as an argument, a tuple element or the value of an assignment, gets the same error as an `if` whose branches all jump away, for example "an argument can't be an expression that jumps away with no value". Before, it compiled wherever `None` fit. Move the jump out of the value.

pony-lint's `safety/exhaustive-match` rule now reports such a `match` when it has no `\exhaustive\` annotation. Add the annotation, which the compiler now accepts on such a `match`.

Before:

```pony
fun f(v: (A | B)): U8 =>
  match v
  | A => return 1
  | B => return 2
  end
  4

fun g(v: (A | B)): U8 =>
  match v
  | A => return 1
  | B => return 2
  else
    return 3
  end
```

After:

```pony
fun f(v: (A | B)): U8 =>
  match \exhaustive\ v
  | A => return 1
  | B => return 2
  end

fun g(v: (A | B)): U8 =>
  match \exhaustive\ v
  | A => return 1
  | B => return 2
  end
```

## Fix false "undefined variable" and "not assigned" errors for variables assigned on every path

The compiler rejected some programs in which every path assigns a local variable, or a field in a constructor, before the program reads it. It rejected a read after a `match` that covers every case without an `else`. It also rejected a read in a `repeat` loop's condition when the body assigns the variable before a `continue`.

This program failed with "can't use an undefined variable in an expression" at the last line:

```pony
actor Main
  new create(env: Env) =>
    env.out.print(f(env.args.size() > 1).string())

  fun f(b: Bool): U8 =>
    var x: U8
    match b
    | true => x = 1
    | false => x = 2
    end
    x
```

This program failed with "Local variable x is not assigned a value in all code paths". The body assigns `x` before the `continue`, so the condition always reads an assigned `x`:

```pony
actor Main
  new create(env: Env) =>
    let c = env.args.size() > 1
    var x: String
    repeat
      x = "a"
      if c then continue end
    until (env.out.print(x); true) end
```

Both programs now compile.

The compiler now checks these reads after type checking. When a program also has an error that the compiler finds earlier, such as a type error, the compiler reports that error and doesn't report "can't use an undefined variable in an expression" or "the left side is undefined but its value is used" until the earlier error is fixed. `ponyc --pass=expr` and pony-lint stop before that check, so they report neither error.

## Reject a constructor call through an unassigned variable whose type is a type parameter

A call such as `x = x.create()` doesn't read `x` when `x` has a written type that is a class, actor, primitive or struct. It only names the type to construct, so the compiler allows it while `x` is unassigned. When the type of `x` is a type parameter, the call reads `x`.

Before, the compiler accepted that call on an unassigned field whose type is a type parameter when a short-circuit `and` or `or` assigned the field on its right side:

```pony
interface Makeable
  new create()

class K[A: Makeable ref]
  var x: A

  new create(a: A, c: Bool) =>
    if c and (x = a; true) then None end
    x.create()
    x = a
```

The right side of the `and` doesn't run when `c` is false, so `x` can be unassigned at `x.create()`. The compiler now rejects this program with "can't use an undefined variable in an expression" at `x.create()`. Assign the field on every path before the call:

```pony
  new create(a: A, c: Bool) =>
    x = a
    x.create()
```

## Fix wrongly rejected types that inherit `iftype` method specializations

Previously, `ponyc` handled some `iftype` method specializations wrongly when a type inherited them from a trait or interface with type arguments:

- When an inherited guard always holds for the type arguments, `ponyc` rejected a type that overrides the method with one unguarded method.
- When part of an inherited `and` or `or` guard always holds or never holds for the type arguments, `ponyc` rejected a type whose own specialization has the rest of the guard.

`ponyc` now handles both cases. For example, `ponyc` rejected `C1` and `C2`. Now it compiles them, and this program prints `2` twice:

```pony
trait T1[A: Any val]
  fun f(): U8 => 0
  fun f(): U8 iftype A <: U8 => 1

class C1 is T1[U8]
  fun f(): U8 => 2

trait T2[A: Any val, B: Any val]
  fun f(): U8 => 0
  fun f(): U8 iftype A <: U8 and B <: U16 => 1

class C2[B: Any val] is T2[U8, B]
  fun f(): U8 iftype B <: U16 => 2

actor Main
  new create(env: Env) =>
    env.out.print(C1.f().string())
    env.out.print(C2[U16].f().string())
```

`ponyc` also uses a different rule to decide that a type provides a trait or interface whose methods have `iftype` specializations. A type no longer needs a specialization with the same guard as each of the supertype's specializations. It is enough that, for every type argument, the method that `ponyc` selects in the type is a subtype of the method that it selects in the supertype. For example, `ponyc` now accepts `Fixed` as a `Sizer`:

```pony
interface Sizer
  fun size[A: Any val](): U8
  fun size[A: Any val](): U8 iftype A <: U32

class Fixed
  fun size[A: Any val](): U8 => 4

actor Main
  new create(env: Env) =>
    let s: Sizer = Fixed
    env.out.print(s.size[U32]().string())
```

`ponyc` never selects a specialization whose guard no type can satisfy, such as `iftype A <: U8 and A <: String`. A type that inherits one without a body no longer has to give it a body. `ponyc` rejected `C` with "no body found for method 'f'", and now compiles it:

```pony
trait T[A: Any val]
  fun f(): U8 => 0
  fun f(): U8 iftype A <: U8 and A <: String

class C[A: Any val] is T[A]
```

## Change how `ponyc` compares `iftype` method specialization guards

`ponyc` reports a specialization as unreachable when an earlier guard, or several earlier guards together, hold for every type that its guard holds for. `ponyc` now decides that from the types that satisfy the guards, and no longer from how the guards are written. So `ponyc` finds more unreachable specializations, and some programs that compiled before no longer compile.

`ponyc` now compares a guard on a tuple, such as `iftype (M, N) <: (U8, U16)`, as `iftype M <: U8 and N <: U16`. This program compiled before, and the specialization with the tuple guard could never run:

```pony
primitive P
  fun f[M: Any val, N: Any val](): U8 => 3
  fun f[M: Any val, N: Any val](): U8 iftype N <: U16 => 1
  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16) => 2
```

`ponyc` now rejects it: "specialization is unreachable because a previous guard matches all the same types". To fix the error, remove the unreachable specialization, or put it before the specialization that makes it unreachable:

```pony
primitive P
  fun f[M: Any val, N: Any val](): U8 => 3
  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16) => 2
  fun f[M: Any val, N: Any val](): U8 iftype N <: U16 => 1
```

`ponyc` now also reports an unreachable specialization when the earlier guard is an `and` guard whose clauses all hold for the later guard's types. This program compiled before, and its last specialization could never run:

```pony
primitive P
  fun f[M: Any val](): U8 => 3
  fun f[M: Any val](): U8 iftype M <: (U8 | U16) and M <: Any val => 1
  fun f[M: Any val](): U8 iftype M <: U8 => 2
```

Put the specialization with the narrower guard first:

```pony
primitive P
  fun f[M: Any val](): U8 => 3
  fun f[M: Any val](): U8 iftype M <: U8 => 2
  fun f[M: Any val](): U8 iftype M <: (U8 | U16) and M <: Any val => 1
```

## Fix rejected `.>` chains on `iso` and `trn` receivers whose value is used

A `.>` chain always discards the chained method's return value, but the compiler checked that value anyway when the chain's own value was used. So it rejected chains on `iso` and `trn` receivers whose method returns a type the receiver can't give out, such as a `ref`. For example, the compiler rejected the last line of this program with "receiver type is not a subtype of target type":

```pony
class Boxed
  var inner: String ref = String
  fun ref get_ref(): String ref => inner

actor Main
  new create(env: Env) =>
    let b: Boxed iso = recover iso Boxed end
    b.>get_ref()
    let t: Boxed tag = b.>get_ref()
```

A multi-step chain such as `b.>get_ref().>get_ref()` was rejected even on its own line, because each step's value is the receiver of the next. These chains now compile.

## Some programs that infer a type from a `.>` chain on an `iso^` or `trn^` receiver now fail to compile or behave differently

Chains on ephemeral `iso^` and `trn^` receivers now keep the receiver's `iso^` or `trn^` even when the chained method returns a type such as a `ref`. Before, `(consume b).>get_ref()` with `b: Boxed iso` had the type `Boxed ref`. Now it is `Boxed iso^`, as it already was when the chained method returned `None`. Where Pony infers a type from such a chain, it now infers `iso` or `trn` instead of `ref`. Code that then used the value as `ref` or `box` no longer compiles:

```pony
class Boxed
  var inner: String ref = String
  fun ref get_ref(): String ref => inner

primitive Id
  fun apply[A](a: A): A => consume a

actor Main
  new create(env: Env) =>
    let b1: Boxed iso = recover iso Boxed end
    let b2: Boxed iso = recover iso Boxed end
    let b3: Boxed iso = recover iso Boxed end
    let w = (consume b1).>get_ref()
    let x = Id((consume b2).>get_ref())
    let a = [(consume b3).>get_ref()]
    let w2: Boxed ref = w // error: w is now Boxed iso
    let x2: Boxed ref = x // error: x is now Boxed iso
    let a2: Array[Boxed ref] = a // error: a is now Array[Boxed iso]
```

A type argument inferred as `Boxed iso` can also fall outside a constraint such as `Boxed #read`, which is a compile error too.

Write the `ref` type where Pony used to infer it. Where Pony infers a type argument from the chain, as for `Id` or a function constrained to `Boxed #read`, writing the type on the binding isn't enough; give the type argument instead:

```pony
    let w: Boxed ref = (consume b1).>get_ref()
    let x = Id[Boxed ref]((consume b2).>get_ref())
    let a: Array[Boxed ref] = [(consume b3).>get_ref()]
```

An inferred type argument can also change which branch an `iftype` takes, so a program can behave differently without a compile error. With `fun describe[T: Boxed #any](x: T): String => iftype T <: Boxed iso then "iso" else "not iso" end` and `b: Boxed iso`, the call `describe((consume b).>get_ref())` returned `"not iso"` and now returns `"iso"`. To keep the old behavior, give the type argument: `describe[Boxed ref]((consume b).>get_ref())`.

## Remove the actor argument from asio event creation

An asio event now belongs to the actor that creates it. The functions that create an event no longer take the owning actor as an argument. This is a breaking change for code that calls them.

In the `net` package, the methods a backend implements lose their first argument: `AsioBackend.create_event` and `create_timer_event`, `TCPBackend.listen` and `connect`, `UDPBackend.bind`, and `ConnectedUDPBackend.bind`.

Before:

```pony
class MyBackend is TCPBackend
  fun ref listen(the_actor: AsioEventNotify, host: String, port: String,
    ip_version: IPVersion): AsioEventID
  =>
    // ...
```

After:

```pony
class MyBackend is TCPBackend
  fun ref listen(host: String, port: String,
    ip_version: IPVersion = DualStack): AsioEventID
  =>
    // ...
```

Code that calls the runtime through its own FFI declarations changes in the same way. `pony_asio_event_create`, `pony_os_listen_tcp`, `pony_os_listen_udp`, `pony_os_connect_tcp`, and the `4` and `6` variants of the last three no longer take the actor.

Before:

```pony
use @pony_asio_event_create[AsioEventID](
  owner: AsioEventNotify,
  fd: U32,
  flags: U32,
  nsec: U64,
  noisy: Bool)

@pony_asio_event_create(this, fd, flags, 0, true)
```

After:

```pony
use @pony_asio_event_create[AsioEventID](
  fd: U32,
  flags: U32,
  nsec: U64,
  noisy: Bool)

@pony_asio_event_create(fd, flags, 0, true)
```

Update every FFI declaration of these functions by hand. When a program has an old declaration and also uses a standard library caller of the same function, the compiler reports conflicting declarations. Otherwise the old declaration still compiles and links, because the function names are the same, and the call passes each argument in the wrong position.

Call these functions from the actor that will receive the event's notifications. An actor can't create an event for another actor.

Every other call on an event must also come from the actor that owns it. A call from another actor now does nothing: for example, an actor can't unsubscribe or destroy an event that another actor created. The same is true for a `_final` that runs in a different actor from the one that owns the event.

The runtime functions `pony_asio_event_subscribe` and `pony_asio_event_send` are no longer exported. `pony_asio_event_create` subscribes the event it returns, and only the runtime sends notifications.

## Require one signature for an actor's `_event_notify`

The runtime sends asio events to an actor's `_event_notify` behaviour. On an actor, that method must now be exactly:

```pony
be _event_notify(event: AsioEventID, flags: U32, arg: U32)
```

The compiler rejects any other signature, for example a wider parameter type or a function in place of the behaviour:

```pony
actor Main is AsioEventNotify
  be _event_notify(event: AsioEventID, flags: (U32 | String), arg: U32) =>
    None
```

```text
the second parameter of an actor _event_notify method must be U32
```

Before, this compiled, and the program crashed when an event arrived, because the runtime builds the message itself and always sends two `U32` values. An actor that has a method named `_event_notify` for another purpose must rename it. A class can still declare `_event_notify` with any signature.

## Fix memory corruption from an asio event ID that an actor doesn't own

A program could corrupt memory, with no FFI of its own, by passing `PonyAsio` a pointer that wasn't one of the calling actor's events:

```pony
use "net"

actor Main
  new create(env: Env) =>
    let storage = Array[AsioEvent].init(AsioEvent, 8)
    PonyAsio.set_readable(storage.cpointer())
```

This wrote into the array's memory. The same was true for an event that belonged to another actor and for an event the actor had already destroyed.

The runtime now checks that the calling actor owns an event before it uses it. A call with any other ID gets the same result as a call with `AsioEvent.none()`.

## Fix a crash when an actor creates an asio event in its `_final`

An actor that created an asio event in its finaliser, for example a timer, was freed while the event was still subscribed. The program crashed when the event's notification arrived. Creating an event for an actor that is being destroyed now returns `AsioEvent.none()`.

## Fix a crash when an asio event is destroyed right after it is unsubscribed

On Linux, macOS and the BSDs, a program that unsubscribed an asio event and destroyed it at once, without waiting for the event's last notification, freed the event while the runtime still had work queued for it. `PonyAsio.unsubscribe` followed by `PonyAsio.destroy` did this, and the program could crash or close another event's file descriptor.

The runtime now frees an event only after the actor has received the event's last notification, the one for which `AsioEvent.disposable(flags)` is true. A `destroy` before that does nothing in a release runtime, and the notification still arrives. A debug runtime stops on an assertion.

This changes what a program must do. Destroy an event when the actor's `_event_notify` gets that notification. A program that destroys an event right after it unsubscribes, and ignores the notification, no longer frees the event: the actor is then never collected, and an event that keeps the program running still does.

Before:

```pony
be dispose() =>
  PonyAsio.unsubscribe(_event)
  PonyAsio.destroy(_event)
  _event = AsioEvent.none()

be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
  if event isnt _event then return end
  // ...
```

After, where `_asio` is the actor's `RuntimeAsio`:

```pony
be dispose() =>
  _asio.unsubscribe(_event)

be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
  if AsioEvent.disposable(flags) then
    _asio.destroy(event)
    if event is _event then _event = AsioEvent.none() end
    return
  end

  if event isnt _event then return end
  // ...
```

## Fix a socket leak when a TCP connection's `from` address doesn't resolve

A `TCPConnection` created with a `from` address that didn't resolve left one socket open for each address of the host it tried to connect to. The runtime now closes those sockets.

## Fix a debug runtime abort when an asio event is unsubscribed twice

On Linux, macOS and the BSDs, a program built with a debug runtime aborted on an assertion when it unsubscribed an event twice, or changed a timer after unsubscribing it. `RuntimeAsio.unsubscribe` and `RuntimeAsio.set_timer` could reach that assertion. After an actor unsubscribes an event, its later requests for that event now do nothing.

Two more kinds of call aborted a debug runtime and now do nothing. One is `RuntimeAsio.resubscribe_read` or `RuntimeAsio.resubscribe_write` on an event that is not one-shot, such as a timer, on Linux and Windows. The other is a call with `AsioEvent.none()`: `set_timer`, `resubscribe_read`, `resubscribe_write` and `destroy` on every platform, and `unsubscribe` on Linux, macOS and the BSDs.

## Fix capability errors on union patterns where one member covers another

A `match` capture or an `as` target with a union type was rejected with "this capture violates capabilities" when one member of the union needed a capability that the matched value didn't have. This happened even when another member of the union, which the matched value's capability allows, matched every value of the matched type that the first member could match. Now the compiler accepts these patterns.

```pony
trait T1
trait T2
class C is (T1 & T2)

primitive Example
  fun same_class(s: String ref) =>
    match s
    | let x: (String ref | String val) => None
    end

  fun trait_member(c: C ref) =>
    match c
    | let x: (T1 box | T2 val) => None
    end
```

This also works when the matched value's type is a union, or a tuple with union elements, and doesn't involve a type parameter: with `v: (C ref | U8)`, `v as (T1 box | T2 val)` compiles, because every `C` is a `T1`, so `T1 box` matches every `C ref` value that `T2 val` could match, and a `U8` matches neither. The same applies to unions inside tuple patterns. Code that matches on such a binding later is still checked against every member of the union, so it can't get a capability that the original value didn't allow.

## Fix compiler crash when a matched class's type argument is a recursive type alias

Matching a value against a pattern of the same generic class could crash the compiler when a type argument was a recursive type alias with no type parameter in it. For example, matching a `Cons[L] ref` against `let x: Cons[None] ref`, where `type L is (None | Cons[L] ref)`, crashed instead of reporting that the pattern can never match. Now the compiler reports the error.

## Fix garbage collection skipping objects in union elements inside tuples paired with `Any`

When a union paired `Any` with a tuple that had a union element containing members with different capabilities (such as `(Any val | (U32, (Bar iso | Foo val)))`), the garbage collector skipped tracing the fields of objects like `Foo val`. The garbage collector could free objects reachable through `Foo val` while the program still used them, both in an actor's own fields and when the value was sent to another actor.

The garbage collector now traces each member of a union element inside a tuple independently, keeping those objects alive.

## Fix definite assignment and consume tracking for short-circuiting `and` and `or`

The compiler previously treated assignments, field initializations, and reassignments of consumed variables or fields on the right side of a short-circuiting `and` or `or` as always executed. When the left operand short-circuited, later code could read an uninitialized or consumed local or field, or use an incomplete `this` inside a constructor.

The compiler now tracks variable and field initialization, constructor field completeness, and consumption of variables, fields, and `this` across both paths of a short-circuiting `and` or `or`. Programs now fail to compile if they read a variable or field that only the right operand assigns or reassigns after consumption, or if a constructor uses `this` or exits when only the right operand initializes a field.

Before:

```pony
fun example(cond: Bool): U64 =>
  var x: U64
  cond and (x = 1; true)
  x
```

After:

```pony
fun example(cond: Bool): U64 =>
  var x: U64 = 0
  cond and (x = 1; true)
  x
```

## Fix auto-recovery accepting method calls on aliased `iso` and `trn` receivers

The compiler previously accepted auto-recovered `ref` method calls on aliased `iso!` and `trn!` receivers, and auto-recovered `box` method calls on aliased `iso!` receivers. The compiler now rejects these calls.

## Evaluate infix binary operators left to right

Previously, user-defined and generic infix binary operators evaluated the right operand before the left operand, while built-in infix operators and explicit operator calls such as `a.add(b)` evaluated the left operand before the right operand. Pony now evaluates every infix binary operator from left to right, and evaluates explicit operator calls such as `a.add(b)`, `a.op_and(b)`, and `a.op_or(b)` with provided arguments before the receiver, matching ordinary method calls.

If existing code depended on evaluating the right operand before the left operand, bind the right operand first or call the operator method explicitly:

Before:

```pony
let result = left() + right()
```

After:

```pony
let result = left().add(right())
```

## Restrict short-circuiting `and` and `or` to static `Bool` infix expressions

Previously, explicit `op_and` and `op_or` calls on `Bool`, as well as infix `and` and `or` in generic code instantiated with `Bool`, short-circuited. Infix `and` and `or` now short-circuit only when the left operand has a static type that is a subtype of `Bool` (ignoring capability) and its `op_and` or `op_or` method is compatible with `Bool.op_and` or `Bool.op_or`. Explicit `a.op_and(b)` and `a.op_or(b)` calls, and generic calls whose type parameter has no `Bool` constraint, now always evaluate both operands.

Before:

```pony
let ok = cond.op_and(may_fail()?)
```

After:

```pony
let ok = cond and may_fail()?
```

## Alias infix binary operator receivers before evaluating the right operand

The compiler now aliases the receiver of an infix binary operator before evaluating the right operand. The compiler skips this alias when the receiver (ignoring parentheses) is a local variable, parameter, or `this` that the right operand does not consume, reassign, or pass to `addressof`.

As a result, the compiler may now reject an infix operator on a non-ephemeral `iso` or `trn` field or expression, or on a local, parameter, or `this` that the right operand consumes, reassigns, or passes to `addressof`. To update affected code, write an explicit method call, or move an `iso` or `trn` `var` field into a local variable with a destructive read. For a `var` local receiver that the right operand reassigns without reading it first, consume the receiver.

Before:

```pony
class Holder
  var f: Item iso = Item

  fun ref check(other: Item val): Bool =>
    f == other
```

After:

```pony
class Holder
  var f: Item iso = Item

  fun ref check(other: Item val): Bool =>
    f.eq(other)
```

## Fix crash when a while loop else clause uses a condition local

The compiler crashed when the `else` clause of a `while` loop used a local declared in the loop's unparenthesized condition.

For example, this program crashed the compiler instead of compiling:

```pony
actor Main
  new create(env: Env) =>
    let result: U64 =
      while let x: U64 = 1; false do
        x
      else
        x
      end
    env.out.print(result.string())
```

Programs that use a local declared in an unparenthesized `while` condition inside the loop's `else` clause now compile.

## Fix definite assignment check for variables assigned only in elseif and else branches

When an `if`, `ifdef`, or `iftype` expression had an `elseif` clause, a variable assigned in the `elseif` and `else` branches was treated as defined after the expression even when the first branch did not assign it.

For example, this program compiled even though `x` had no value when `c` was `true`:

```pony
actor Main
  fun run(c: Bool, d: Bool): U8 =>
    var x: U8
    if c then
      0
    elseif d then
      x = 2
    else
      x = 3
    end
    x
```

The compiler now rejects reading `x` after the `if` with `can't use an undefined variable in an expression`. Assign the variable in every branch or give it an initial value before the `if`.

## Fix a tuple of unions being accepted as the union of its combinations

`ponyc` treated a tuple of unions, such as `((U8 | None), Bool)`, as a subtype of the union of its combinations, `((U8, Bool) | (None, Bool))`. The two types were then equal for the type checker, but a tuple and a union have different layouts in memory. A generic type that takes one as its type argument was accepted where the other was required, and the program read memory with the wrong layout:

```pony
class Cell[A: Any val]
  var v: A
  new create(v': A) => v = v'

actor Main
  new create(env: Env) =>
    let c: Cell[((U8, Bool) | (None, Bool))] =
      Cell[((U8 | None), Bool)]((U8(42), true))
    match c.v
    | (let n: U8, let b: Bool) => env.out.print("U8")
    | (None, let b: Bool) => env.out.print("None")
    end
```

This program compiled and crashed when it ran. `ponyc` now rejects it with `right side must be a subtype of left side`.

A `match` could also break memory safety with these types. A `match` on a value of type `(((U8 | String), Bool) | F32)` with the case `| let p: ((U8, Bool) | F32) =>` could run the wrong case and crash. `ponyc` now rejects that capture. The section "A tuple of unions is no longer a subtype of the union of its combinations" describes the rule.

## A tuple of unions is no longer a subtype of the union of its combinations

`((A | B), C)` is no longer a subtype of `((A, C) | (B, C))`. The other direction still holds: `((A, C) | (B, C))` is a subtype of `((A | B), C)`. Code that passes, assigns or returns a tuple of unions where the union of tuples is required no longer compiles. The same holds for a type argument, and an `iftype` no longer treats the tuple of unions as a subtype of the union of tuples.

A `match` case can also no longer bind a whole tuple as a type that the tuple isn't a subtype of, even when each element could match. This applies to a capture `let p: T`, to `let _: T`, and to a value pattern whose `eq` takes such a type, also inside a tuple pattern. It applies to `x as T` too, for each part of `T` that isn't written as a tuple. The error is `the compiler can't yet match a whole tuple against a type that the tuple isn't a subtype of for every type argument`. Match the tuple's elements with a tuple pattern. For `x: ((U64 | None), Bool)`, write `x as (U64, Bool)` with the tuple type itself.

The rule also applies to a tuple with an interface, trait or type-parameter element, such as `(Any val, Bool)` matched with a capture whose type is an alias of `(U64, Bool)`, and to a capture type that has a type parameter as a tuple element. A tuple whose elements are all classes, actors, primitives or structs isn't affected.

The compiler doesn't apply this check when the match operand's type is a type parameter. If the type argument is such a tuple, the case matches when each element does.

The After example also shows how to pass a tuple of unions where the union of tuples is required: match the elements and build the tuple again.

Before:

```pony
primitive P
  fun f(x: ((U64 | None), Bool)): U64 =>
    match x
    | let p: ((U64, Bool) | (None, Bool)) => g(p)
    end

  fun g(p: ((U64, Bool) | (None, Bool))): U64 =>
    match p
    | (let u: U64, _) => u
    | (None, _) => 0
    end
```

After:

```pony
primitive P
  fun f(x: ((U64 | None), Bool)): U64 =>
    match x
    | (let u: U64, let b: Bool) => g((u, b))
    | (None, let b: Bool) => g((None, b))
    end

  fun g(p: ((U64, Bool) | (None, Bool))): U64 =>
    match p
    | (let u: U64, _) => u
    | (None, _) => 0
    end
```

A `match` with tuple patterns that cover every combination of the element unions is still exhaustive.

## Fix object literals that are actors rejecting `embed` fields and fields that aren't sendable

An object literal with a behaviour is an actor. Its field initialisers used to run in the actor that creates the literal, where the literal is written, and their values were sent to the new actor. So a field couldn't have a type that isn't sendable, such as `String ref`, and couldn't be an `embed` field. A field initialiser could also raise an error into the code that creates the literal, which a named actor's constructor can't do.

The field initialisers now run in the new actor's constructor, as a named actor's do. These fields now compile:

```pony
class Cell
  var n: U64 = 0

actor Main
  new create(env: Env) =>
    let a = object
      let s: String ref = String .> append("hello")
      embed c: Cell = Cell
      be show() => env.out.print(s.clone())
    end
    a.show()
```

An initialiser can read the fields declared before it, and it can call the literal's behaviours and `fun tag` methods, as in a named actor. The name of the current field or of a later field refers to a variable where the literal is written, and the literal captures that variable, as it does for a name a behaviour uses. For example, `let env: Env = env` captures the `env` outside the literal.

An initialiser can still move a variable into the new actor with `consume`, as in `let buf: Array[U8] iso = consume buf`. The consume runs where the literal is written, so the code after the literal can't use the variable, and the new actor gets the value. An initialiser can also consume a field of a variable, as in `consume h.b`, when the assignment that the literal is in gives the field a new value. The value must be sendable. A consumed `trn` value goes to the new actor as a `val`.

## Run the field initialisers of an object literal that is an actor in the new actor

An object literal with a behaviour is an actor. Its field initialisers now run in the new actor's constructor, as a named actor's do, not where the literal is written. The constructor runs asynchronously, as a behaviour does, so the initialisers can run after the code that follows the literal. Some programs that compiled before are now rejected or behave differently:

- An initialiser that can raise an error is rejected with `an actor constructor must handle any potential error`.
- The literal captures each variable from outside the literal that an initialiser uses, so that variable must be sendable: `this parameter must be sendable (iso, val or tag)`. This includes a field of the enclosing object. The new actor gets an alias of a captured `iso` variable, which is a `tag`. An initialiser can't read through it, so a call such as `buf.size()` is rejected. If an initialiser of the literal consumes the variable, the initialisers get the `iso` itself.
- An initialiser that assigns a variable from outside the literal changes the new actor's copy of the variable. The variable outside keeps its value.
- `this` in an initialiser is the new actor, not the enclosing object. A bare call such as `helper()` no longer calls a method of the enclosing object. It is rejected with `cannot capture "helper", can only capture fields, parameters and local variables`, or it calls the literal's own method of that name. `__loc.type_name()` and `__loc.method_name()` give the literal's generated type name and `create`, not the enclosing type and method.
- `break` and `continue` in an initialiser can't leave a loop that the literal is in (`must be in a loop`), and `return` is rejected (`return must occur in a method body`).
- An initialiser that reads a variable from outside the literal, and doesn't consume it, can't declare a local with the same name outside a nested lambda or object literal, even where the local isn't in scope. The compiler rejects it with `can't reuse name`. An initialiser that consumes the variable can also be rejected where the local isn't in scope at the `consume`, in three layouts. The first is a local declared anywhere in a `for` or `with`, its bindings included, with the `consume` elsewhere in that `for` or `with`, as in `with b = consume b do b.size() end` or a `consume b` in the `else` clause of `for b in`. The second is a local declared in a `match` case whose body an earlier case shares, as in `| let k: U64 | let b: Buf val => (consume b).size()`. The compiler rejects these two with `can't reuse name`. The third is a local in a nested lambda's capture value, which makes the compiler reject the `consume` with `consuming a field is only allowed if it is reassigned in the same expression`. Give the local another name.
- A constructor written in the literal also runs the field initialisers. So it can't assign a `let` field that has an initialiser, and the literal is rejected if an initialiser uses a variable from outside the literal.

Move code that can't run in the new actor out of the initialiser, and compute the value before the literal. This applies to a call that can raise an error, a use of a variable that isn't sendable, and a `break`, `continue` or `return`. Before:

```pony
actor Main
  new create(env: Env) =>
    let xs: Array[U64] val = [1; 2]
    try
      let a = object
        let x: U64 = xs(5)?
        be show() => env.out.print(x.string())
      end
      a.show()
    end
```

After:

```pony
actor Main
  new create(env: Env) =>
    let xs: Array[U64] val = [1; 2]
    try
      let x' = xs(5)?
      let a = object
        let x: U64 = x'
        be show() => env.out.print(x.string())
      end
      a.show()
    end
```

To use the enclosing object in an initialiser, give it a name before the literal. Before:

```pony
actor Main
  new create(env: Env) =>
    let a = object
      let main: Main = this
      be show() => None
    end
```

After:

```pony
actor Main
  new create(env: Env) =>
    let me: Main = this
    let a = object
      let main: Main = me
      be show() => None
    end
```

## Fix the type of a `repeat` loop without an `else` clause

A `repeat` loop without an `else` clause got `None` in its type, even when no `continue` and no `break` without a value targets the loop. So this didn't compile:

```pony
actor Main
  fun f(): U32 =>
    repeat U32(1) until true end

  new create(env: Env) =>
    f()
```

It failed with `function body isn't the result type`, because the loop's type was `(U32 | None)`. The loop's type is now `U32`. When a `continue` or a `break` without a value targets the loop, `None` is still part of its type.

When the loop's body can end without a jump, a variable that the body and every `break` with a value define is now defined after the loop too. Before, the missing `else` counted as a path that didn't define it.

## Report code that handles the `None` a `repeat` loop without `else` can't produce

Because such a loop's type no longer includes `None`, code that handled a `None` from it now fails to compile:

```pony
match repeat U32(1) until true end
| let v: U32 => v
| None => 0
end
```

This fails with `this pattern can never match`. Remove the `None` case:

```pony
match repeat U32(1) until true end
| let v: U32 => v
end
```

A cast such as `(repeat U32(1) until true end) as U32` now fails with `Cannot cast to same type`; remove the cast. An inferred local such as `var x = repeat U32(1) until true end` now has the type `U32`, so assigning `None` to it later fails with `right side must be a subtype of left side`; declare the type you need, such as `var x: (U32 | None) = ...`.

## Accept a class as an interface through the types it lists after `is`

When a method of a class returns the class with its type argument wrapped in another type, such as `fun f(): Q[W[X]]`, the compiler couldn't show that the class is a subtype of an interface. It now also accepts the class as the interface when a type that the class lists after `is` is a subtype of that interface:

```pony
primitive P1
class W[X]

interface I
  fun f(): I
  fun o(): U32

trait A
  fun f(): A
  fun o(): U32

class Q[X] is A
  let _n: U32
  new create(n: U32) => _n = n
  fun f(): Q[W[X]] => Q[W[X]](_n + 1)
  fun o(): U32 => _n

actor Main
  new create(env: Env) =>
    let i: I = Q[P1](7)
    env.out.print(i.o().string())
```

Before, `let i: I = Q[P1](7)` failed with `right side must be a subtype of left side`, although `let a: A = Q[P1](7); let i: I = a` compiled. A `Q[P1]` argument for a type parameter constrained by `I` failed too, and so did a class whose own `is` list has the same shape, such as `class Q2[X] is A2` with `fun f(): Q2[W[X]]`, where `A2` is an interface with `fun f(): A2`. These compile now.

Code that checks the type at compile time also took the wrong branch. `iftype T <: I` took the `else` branch for `T = Q[P1]`, a method specialization guarded by `iftype T <: I` wasn't selected, and `match t | let i: I => ...` with `t: T` skipped the case. They now treat `Q[P1]` as an `I`.

## Report unneeded `else` clauses, cases and casts on classes that are an interface through the types they list after `is`

Because a class like `Q[P1]` above is now an `I`, a `match` or `as` whose value can only be a `Q[P1]` or another `I` now gets the same errors as a `match` or `as` on a value of type `I`. For example, with `class R is I`:

```pony
let x: (Q[P1] | R) = Q[P1](7)

match x
| let i: I => env.out.print("i")
else
  env.out.print("else")
end
```

This compiled before and now fails with `match is exhaustive, the else clause is unreachable`. A later case after `| let i: I` fails with `match contains unreachable cases`, and `x as I` fails with `Cannot cast to subtype`. Remove the `else` clause, the later cases or the cast.

## Fix `==` on object literals and lambdas that are primitives

An object literal with a behaviour is an actor. Any other object literal or lambda with no fields, no captures, and either no capability or a `val`, `box` or `tag` capability is a primitive. A lambda can take its capability from the lambda type it is assigned to.

`==` and `!=` on an object literal or lambda that is a primitive failed to compile with "argument not assignable to parameter". They now compile:

```pony
actor Main
  new create(env: Env) =>
    let p = object fun f(): U8 => 1 end
    let f = {() => None}
    env.out.print((p == p).string())
    env.out.print((f != f).string())
```

Such an object literal or lambda also works as a `match` pattern now, when the value that is matched is a `val`. `==` and `!=` on a bare lambda, a partial application or `__loc` still don't compile.

## Change what constructors written in object literals that are actors or primitives return

An object literal with a behaviour is an actor. Any other object literal or lambda with no fields, no captures, and either no capability or a `val`, `box` or `tag` capability is a primitive.

A constructor written in an object literal that is an actor returned a `ref` to the new actor. Code that held that `ref` could call the actor's `fun ref` methods and read its fields from another actor. Such a constructor now returns a `tag`, as a named actor's constructor does. Send the new actor a message in place of the call.

Before:

```pony
let a = object
  var n: U64 = 0
  new make() => n = 0
  be b() => n = n + 1
  fun ref bump(): U64 => n = n + 1
end
a.make().bump()
```

After:

```pony
let a = object
  var n: U64 = 0
  new make() => n = 0
  be b() => n = n + 1
end
a.make().b()
```

A constructor written in an object literal that is a primitive returned a `ref`, so a `fun val` method could not be called on its result. It now returns a `val`, as a named primitive's constructor does. A `fun ref` method can no longer be called on that result. Make the method a `fun box` or a `fun val`.

Before:

```pony
let p = object
  new make() => None
  fun ref g(): U8 => 1
end
p.make().g()
```

After:

```pony
let p = object
  new make() => None
  fun box g(): U8 => 1
end
p.make().g()
```

An object literal that is an actor or a primitive no longer provides an interface whose constructor is a `ref` constructor, such as `new make()`. A named actor or primitive doesn't either. Write `new tag make()` in the interface for an actor and `new val make()` for a primitive.

Before:

```pony
interface I
  new make()
  be b()

let a = object is I
  new make() => None
  be b() => None
end
```

After:

```pony
interface I
  new tag make()
  be b()

let a = object is I
  new make() => None
  be b() => None
end
```

## Fix a lambda being rejected for a local with the same name as a field that isn't set yet

In a constructor, before a field was set, ponyc rejected a lambda that declared and used a local with the same name as that field. The lambda uses its own local, not the field, so the program is valid. This didn't compile:

```pony
class K
  let x: U8
  let g: {(): U8} val

  new create() =>
    g = {(): U8 => let x: U8 = 1; x}
    x = 3
```

```
Error:
main.pony:6:35: can't use an undefined variable in an expression
    g = {(): U8 => let x: U8 = 1; x}
                                  ^
```

The same happened for a `var`, a match capture, a `for` or `with` name, and a local in a field initialiser or a method of an object literal inside the lambda. ponyc now accepts all of them. A lambda that reads the field itself before the field is set is still an error.

## Fix a nested lambda capturing a field that isn't set yet or a consumed variable

A lambda can capture a variable by name, as in `{()(x) => ...}`. When that lambda was inside another lambda or inside a method of an object literal, ponyc checked the capture against the end of the enclosing method, not against the place where the outer literal is written. Two kinds of invalid program compiled.

In a constructor, a lambda inside a method of an object literal could capture a field before the constructor set it:

```pony
class Foo
  let x: U8

  new create() =>
    let o = object
      fun f() => let g = {()(x): None => None}
    end
    x = 1
```

A lambda inside another lambda or inside a method of an object literal could capture a variable that was already consumed, when a later line assigned the variable again:

```pony
var s: String val = "abc"
let t = consume s
let f = {(): None =>
  let g = {()(s): None => None}
  None
}
s = "x"
```

Both are now compile errors. The first reports `can't capture field "x" before it's initialized`. The second reports `can't use a consumed local or field in an expression`. To fix either one, write the literal after the field is set or the variable is assigned.

## Fix `return` at the end of a `with` block being rejected when the block isn't at the end of the method

ponyc rejected a `return` that was the last expression of a `with` block, wherever the `with` block was. That is right when the `with` block ends the method, because the `return` then exits nothing early. It was wrong when the `with` block doesn't end the method, for example when the block is inside an `if` or a loop and the method has more code after that. This program didn't compile:

```pony
class Resource
  fun dispose() => None

primitive P
  fun f(cond: Bool): U8 =>
    if cond then
      with r = Resource do
        return 1
      end
    end
    2
```

```
Error:
main.pony:8:9: use return only to exit early from a with block, not at the end
        return 1
        ^
```

ponyc now accepts it. `f(true)` disposes `r` and returns `1`. A `return` at the end of a `with` block that ends the method is still an error.

## Report unreachable code after a `with` block, a `for` loop or a parenthesized sequence that always jumps away

ponyc reports code that follows an expression that always jumps away, such as an `if` whose branches all `return`. It didn't report that code in three cases: after a `with` block, after a `for` loop whose body and `else` clause both jump away, and when the expression was inside parentheses. Each of these methods compiled, and its last line never ran:

```pony
class Resource
  fun dispose() => None

primitive P
  fun f(cond: Bool, out: OutStream) ? =>
    with r = Resource do
      if cond then return else error end
    end
    out.print("never printed")

  fun g(xs: Array[U8] box, out: OutStream) ? =>
    for x in xs.values() do
      return
    else
      error
    end
    out.print("never printed")

  fun h(cond: Bool, out: OutStream) ? =>
    (if cond then return else error end)
    out.print("never printed")
```

One form didn't compile at all. When both branches of the `if` in a `with` block were a `return` and a `let` followed the block, ponyc failed with "Module verification failed: Terminator found in the middle of a basic block" and printed "Please file an issue ticket":

```pony
with r = Resource do
  if cond then return else return end
end
let x = "never assigned"
```

ponyc now rejects all of these with "unreachable code", as it already did for a `while` loop and for an `if` without parentheses. If this breaks your build, delete the code that the error points to. It never ran.

Before:

```pony
with r = Resource do
  if cond then return else error end
end
out.print("never printed")
```

After:

```pony
with r = Resource do
  if cond then return else error end
end
```

## Fix tuple matches out of `Any` that broke reference capabilities

Matching a value of an empty interface such as `Any` against a tuple pattern could take an element out with a stronger capability than the element had. A program could write to a `val` string, read a `tag` reference as `val`, or hold two unique references to one object, all without FFI:

```pony
actor Main
  new create(env: Env) =>
    let imm: String val = recover val String .> append("immutable") end
    let a: Any ref = (String, imm)
    match a
    | (_, let m: String ref) =>
      m.append("-MUTATED")
    end
    env.out.print("imm=" + imm)
```

This printed `imm=immutable-MUTATED`. It's now a compile error, because `String val` isn't an `Any ref`. Splitting a tuple held as `Any iso` into two `iso` references with a `match` is also a compile error now. So is a tuple type argument whose viewpoint element, such as `K->String trn`, can give a capability that the constraint doesn't allow.

Issue #7657 tracks remaining cases where a match pattern uses a type parameter or an intersection.

## Check each tuple element against an empty interface's capability

A tuple has no capability of its own. `ponyc` used to give it one when it compared the tuple with an empty interface such as `Any`, derived from the tuple's elements. So `(USize, Worker tag)` was an `Any val` and satisfied `Any #read`, and `(String ref, String val)` was an `Any ref`. Now a tuple is a subtype of an empty interface only when every element is, with the interface's capability and ephemerality. It satisfies an empty-interface constraint such as `Any #read` only when every element does. Both rules apply to nested tuples.

Some programs that compiled before now fail. `(USize, Worker tag)` is no longer an `Any val` and doesn't satisfy `Any #read`. It is an `Any tag`, and it satisfies `Any #send`.

Before:

```pony
actor Worker

type Entry is (USize, Worker tag)

class Queue[T: Any #read]
  let _data: Array[T] = Array[T]
  fun ref push(value: T) => _data.push(value)

actor Main
  new create(env: Env) =>
    Queue[Entry].push((1, Worker))
```

After:

```pony
actor Worker

type Entry is (USize, Worker tag)

class Queue[T: Any #send]
  let _data: Array[T] = Array[T]
  fun ref push(value: T) => _data.push(consume value)

actor Main
  new create(env: Env) =>
    Queue[Entry].push((1, Worker))
```

An `iftype` on a type argument that is a tuple can now take the other branch, with no compile error. For example, `iftype A <: Any #read` is false for `A = (USize, Worker tag)`. In the standard library, `Array.clone`, `List.clone`, `HashSet.clone` and `HashMap.clone` check their element types against `Any val`. So cloning an `Array[(USize, Worker tag)]` now returns a `ref` array instead of an `iso^` one.

When a `match` takes a tuple out of an `iso` or `trn` empty interface, every two elements that it binds must be able to refer to the same object, because two elements of that tuple can be the same object. An `iso` can only refer to the same object as a `tag`. A `trn` can refer to the same object as a `box` or a `tag`. A `ref` can't refer to the same object as a `val`. A `_` binds nothing. Because `U8` is a `val`, this now fails to compile:

```pony
primitive P
  fun f(x: Any iso) =>
    match consume x
    | (let s: String iso, let n: U8) => None
    end
```

The same check runs when a generic `match` is compiled for each type argument. A case whose pattern is a type parameter bound to such a tuple, for example `(String iso, U8)`, now doesn't match, with no compile error, and the `match` takes its `else` branch.

## Restrict what a class's `_final` can do with `this`

When the garbage collector runs a class instance's `_final`, the objects that instance's fields refer to may already have been freed, or another actor may still be using them. A `_final` that read such a field could read freed memory or race with that other actor. In a class's `_final`, `this` is now a `tag`, except when the code reads a field of `this` whose type is a primitive (such as `I32`, `Bool`, `None`, or your own `primitive`) or a `Pointer`. A class's `_final` can read such a field directly or through `embed` fields, as in `_inner.fd`, where `_inner` is an `embed` field. A `Pointer[A]` field reads as `Pointer[A] tag`, which you can still test with `is_null()` and pass to an FFI call that takes a `Pointer[A] tag` or a `Pointer[None]`.

The rule covers every class `_final` (named classes, object literals and lambdas named `_final`) and every trait's default `_final`, whichever type inherits it. A `_final` written in an actor or a primitive is unchanged.

Reading any other field is now a compile error in a class's `_final`. That includes a union of primitives such as `(I32 | None)`, a tuple, a field whose type is a type parameter, and a `NullablePointer`. Using an `embed` field as a value, and calling a method that needs more than a `tag` receiver, are also errors. Keep what the cleanup needs in primitive and `Pointer` fields, using a value such as `-1` in place of `None`, and do any other cleanup in a method your code calls, such as `dispose`. An `embed` field's own `_final` runs before the enclosing class's `_final`, so a `Pointer` you read through an `embed` field may already have been released by that field's `_final`.

Before:

```pony
use @ctx_free[None](ctx: Pointer[_Ctx] box)

primitive _Ctx

class Session
  let _ctx: Pointer[_Ctx]
  let _name: String

  new create(ctx: Pointer[_Ctx], name: String) =>
    _ctx = ctx
    _name = name

  fun _final() =>
    if _name.size() > 0 then @ctx_free(_ctx) end
```

After:

```pony
use @ctx_free[None](ctx: Pointer[_Ctx] tag)

primitive _Ctx

class Session
  let _ctx: Pointer[_Ctx]
  let _name: String

  new create(ctx: Pointer[_Ctx], name: String) =>
    _ctx = ctx
    _name = name

  fun _final() =>
    if not _ctx.is_null() then @ctx_free(_ctx) end
```

The FFI declaration now takes a `Pointer[_Ctx] tag` instead of a `Pointer[_Ctx] box`, because that is what `_final` reads from `_ctx`, and the `if` condition no longer reads `_name`.

## `File` no longer writes queued data or syncs when it is garbage collected

When a `File` was garbage collected without a call to `dispose`, its `_final` wrote any data queued with `queue` or `queuev` and synced the file if it had been written. Its `_final` now only closes the file, so queued data that was never written is lost and nothing is synced. Call `dispose` when you are done with a `File`. It writes queued data, syncs the file if its path has the `FileSync` capability, and closes it.

Before:

```pony
use "files"

actor Main
  new create(env: Env) =>
    let path = FilePath(FileAuth(env.root), "log.txt")
    let file = File(path)
    file.queue("queued line\n")
```

0.78.2 wrote the queued line when the `File` was garbage collected. Now the line is lost unless the program calls `dispose`, directly or through a `with` block:

```pony
use "files"

actor Main
  new create(env: Env) =>
    let path = FilePath(FileAuth(env.root), "log.txt")
    let file = File(path)
    file.queue("queued line\n")
    file.dispose()
```

A `FileStream` is unchanged: it writes the data from each `print`, `write`, `printv` and `writev` as the behaviour runs, and when it is garbage collected it still syncs its file before the file is closed.

## Fix an intersection not being a subtype of a union that contains a supertype of it

The compiler didn't treat an intersection type such as `(Bar val & Qux val)` as a subtype of a union such as `((Bar box & Qux box) | A)`, even though the intersection is a subtype of the union's first member. A method call on a value of type `((Bar val & Qux val) | A)` needs that check, so it failed with "receiver type is not a subtype of target type". The intersection is now a subtype of the union, so this compiles:

```pony
trait val Bar
  fun bar(): String

trait val Qux

primitive P
  fun f[A: Bar val](x: ((Bar val & Qux val) | A)): String =>
    x.bar()
```

## A match on an intersection-typed value can now be exhaustive

A value whose type is an intersection is now a subtype of the union of a match's case types when it is a subtype of one of them, so the match is exhaustive. Code that compiled before can now fail because an `else`, or a later case, can never run:

```pony
trait A
trait B

primitive P
  fun f(x: (A & B)): String =>
    match x
    | let ab: (A & B) => "ab"
    else
      "other"
    end
```

This now fails with "match is exhaustive, the else clause is unreachable". Remove the `else`, or the later case that the error points at.

## Fix unsound types after an `iftype`

Inside `iftype A <: Bar then ... end`, the compiler treats the type parameter `A` as a `Bar`. It kept treating it that way in the type of the `iftype` expression, which is used after the `iftype`, where the condition might not hold. Code after the `iftype` could then store a value of the condition's type where the program expected an `A`, even when `A` didn't meet the condition. Programs like this compiled and then crashed:

```pony
primitive P
  fun f[A: Stringable val](a: A): String =>
    var w = iftype A <: U8 then a else "x" end
    w = U8(200)
    match w
    | let s: String => "string: " + s
    else
      "other"
    end
```

`P.f[String]("a")` crashed. The type of an `iftype` now works the way a `match` expression's type does: where the `then` branch's value has the narrowed type `A`, the `iftype`'s type has the condition's type instead. Here `w` is a `(U8 | String)`, so `w = U8(200)` stores a `U8` in a variable whose type allows one, and the program prints `other`. A `break` value from inside an `iftype` branch gets its type the same way. When the condition has an `&` that isn't a valid intersection type, the value gets the closest type that is valid, or keeps `A` if there is none.

This also fixes these related problems:

- An `iftype` branch that creates an object of a generic class with the narrowed type parameter as its type argument, such as `Inc[B](b)` for `class Inc[X: (U8 | None)] is Show` under `iftype B <: U8`, failed in code generation when the `iftype`'s value was used. Outside the branch, such a value now has the types its class provides (`Show`). If the class provides nothing, or `Inc` is a struct, you can only use the value where it goes straight to a declared type that it fits in the branch, as in `let i: Inc[U8] = iftype B <: U8 then Inc[B](b) else Inc[U8](0) end`.
- A lambda, object literal, or partial application built in an `iftype` branch and used after it failed in code generation or crashed the compiler for type arguments where the branch doesn't run. Its type is now valid for every type argument: a narrowed value that is captured without a written type is a field of the condition's type.
- Code that passed an `iftype`'s value to a generic method, such as `Show(v)` where `Show.apply` is `fun apply[T: Stringable val](t: T)`, failed in code generation when the type argument for `A` didn't meet the condition. It now compiles and runs.
- A number literal in an `iftype`'s `else` branch was checked as if the condition held. `iftype A <: U16 then a else 300 end` returned `44` when `A` was `U8`, and `iftype A <: F32 then a else 1.5 end` crashed the compiler when `A` was `U8`. The literal now gets its type from the `then` branch's value outside the branch, as it would in an `if`: here `U16` and `F32`.

## Some programs that rely on an `iftype` condition after the `iftype` no longer compile or behave differently

Fixing the unsound `iftype` types above means the type of an `iftype` expression no longer includes the narrowed `A`, an `A` that meets the condition. Some programs that were safe relied on that and now fail to type-check. For example:

```pony
trait val Foo
  fun foo(): String

trait val Bar

primitive P
  fun f[A: Foo val](a: A, b: A): String =>
    let w = iftype A <: Bar val then a else b end
    w.foo()
```

`w` is now a `(Bar val | A)`, and `Bar` has no `foo`. Write the type you need, or do the work inside the branch:

```pony
primitive P
  fun f[A: Foo val](a: A, b: A): String =>
    let w: A = iftype A <: Bar val then a else b end
    w.foo()
```

An `iftype` whose value goes straight to a declared type (a `let` or `var` with a type, an assignment, an argument, a default argument, a `return`, or a method's result, also inside parentheses) is checked one branch at a time, so `let w: A = ...` is accepted. An `iftype` in another position, such as inside an `if` branch or a tuple, gets the `iftype`'s own type instead. Move it to its own `let` with a declared type.

The type of a lambda, object literal, or partial application built in an `iftype` branch is now valid outside the branch. In a type that you write in the literal, or that the compiler infers from the type the literal is used as, the narrowed parameter's name now means the parameter itself, without the condition. So under `iftype A <: Bar`, the `x` in `{(x: A): String => x.bar()}` is no longer known to be a `Bar`. The same applies to the fields of an object literal, to local variables in its methods, and to a lambda capture with a written type, such as `(b: A = a)`. The value of a capture, and the initialiser of a field when the object literal isn't an actor, are still checked with the condition. That doesn't apply to a literal inside a method of another literal: its captures and field initialisers are checked without the condition, like the rest of that method. Write the condition's type instead, capture the value, or test the condition again in the literal:

```pony
// Before: compiled, now a type error
{(x: A): String => x.bar()}

// After
{(x: Bar): String => x.bar()}
{(): String => a.bar()}
{(x: A): String => iftype A <: Bar then x.bar() else "" end}
```

Only the last form works when the condition's type isn't valid without the condition. That is the case for `iftype A <: Comparable[A] val`, because `Comparable` needs an `A` that is `Comparable` itself.

An `iftype` in the literal uses only its own condition. Under `iftype A <: Bar`, `{(x: A): String => iftype A <: U8 then x.bar() else "" end}` is an error. Test both conditions in the literal instead: `iftype A <: (U8 & Bar)`.

If only the condition makes `A` sendable, `object val let _v: A = a end` is rejected with `this parameter must be sendable (iso, val or tag)`, and `{(x: A): A => let y = x; y}` is rejected because `y` isn't an `A`. If only the condition makes `A` a number type, a number literal isn't an `A` in the literal: under `iftype A <: U8`, write `{(): U8 => 3}` instead of `{(): A => 3}`. And `A` can't be a member of an intersection type: write `(x: (Bar & Stringable val))` instead of `(x: (A & Stringable val))`. A capability that you write on `A` has to be the one that `A`'s constraint gives it: with `A: Any #share` under `iftype A <: Bar val`, write `{(x: Bar val): U8 => 1}` instead of `{(x: A val): U8 => 1}`.

A capture without a written type has the condition's type, so an `iftype` on `A` inside the lambda doesn't narrow that value. It also means that `{(): A => a}` no longer compiles: `a` is a `Bar` there, and a `Bar` isn't an `A`. Give the capture its type, as in `{()(b: A = a): A => b}`. The field initialisers of an actor literal run in the actor, outside the branch, so the same applies to a value that one of them uses: write `let _v: Bar = a` instead of `let _v: A = a`. An `iftype` nested in the branch has only its own condition's type outside it: under `iftype A <: Bar`, the value of `iftype A <: Qux then a else ... end` is a `Qux`, not a `Bar`. To use both conditions, do the work inside the inner branch, where the value meets both, or test the value with `match`.

A lambda, object literal, or partial application in the branch can't capture a value whose type has the narrowed `A` as a type argument of a class that requires the condition, such as a `Holder[A]` for `class Holder[X: (U8 | None)]`, because the class built for it is defined outside the branch. Call the method in the branch and capture its result instead.

A number literal in one branch of an `iftype` now unifies with the types the other branches' values have outside the `iftype`, as in an `if`. Before, a literal in the `else` branch had the type `A`, so it took the type argument's type (`U16` for `P.f[U16]`). A program can now compute a different value, without a compile error:

```pony
primitive P
  fun f[A: (U8 | U16)](a: A): String =>
    (iftype A <: U8 then a else 250 + 10 end).string()
```

`P.f[U16](0)` printed `260` and now prints `4`: the literal is a `U8`, so `250 + 10` wraps. Using such an `iftype` as an `A`, by returning it or binding it with `let x: A = ...`, is now a type error, because the `else` branch's `U8` isn't an `A`. With the same `A`, when the condition's type isn't a number type, as in `iftype A <: Integer[A] val then a else 300 end`, the literal now fails to compile with "could not infer literal type". Give the literal the type you want, such as `U16(250) + 10`. To produce an `A`, compute the value in a branch whose condition gives `A` a number type, such as `elseif A <: U16 then U16(250) + 10`.

A type argument that the compiler infers from a value can also change without a compile error. A narrowed value that is captured without a written type, and an `iftype`'s value after the `iftype`, have the condition's type, so a generic method called with them infers that type instead of the narrowed `A`:

```pony
primitive Show
  fun show[T: Stringable val](t: T): String =>
    iftype T <: U8 then "u8 " + t.string() else "other " + t.string() end

primitive P
  fun f[A: Any val](a: A): String =>
    iftype A <: Stringable val then
      let l = {(): String => Show.show(a)}
      l()
    else
      "no"
    end
```

`P.f[U8](7)` printed `u8 7` and now prints `other 7`, because `Show.show` is called with `T = Stringable val` inside the lambda. `T` is also `Stringable val` if you give a lambda parameter or a field the condition's type, as suggested above. To keep the old behavior, make the call in the branch, as in `let s = Show.show(a)`, and capture its result. If `A`'s own constraint allows the call, you can write the capture's type instead, as in `{()(b: A = a): String => Show.show(b)}`.

## Speed up scheduling actors

Scheduling an actor to run is now cheaper. In our message-passing benchmarks, throughput rose by up to 7%. One benchmark, where thousands of actors flood a single receiver, got a few percent slower.

## `--features=-cx16` now turns cx16 off on x86-64

ponyc used to add `+cx16` to every x86-64 target, even when `--features` turned it off. Now cx16 is an ordinary feature: it is on when the target CPU has it, and `--features=-cx16` turns it off. ponyc still keeps SSE, SSE2, 64bit and 64bit-mode enabled on x86-64.

This also applies to C code that ponyc compiles from your C shims. If that code uses 16-byte atomic operations and you build with `--cpu=x86-64`, or with `--triple` and no `--cpu`, pass `--features=+cx16`.

## Apply a type alias's capability under the viewpoint in the alias

A capability written on a type alias whose body is a viewpoint, such as `V[Foo val] ref` with `type V[X] is box->X`, used to replace what the viewpoint gave. So `V[Foo val] ref` was `Foo ref`, while generic code saw the viewpoint whenever a type argument was a type parameter. The meaning of the alias changed with its type arguments. With a type parameter on the left of the viewpoint, as in `W[Y, Foo ref] ref` with `type W[A, X] is A->X`, generic code could return a field of a `val` object as a `ref`.

The capability now applies to what the alias names, and the viewpoint applies on top of it, whatever the type argument is. `V[Foo val] ref` is `box->(Foo ref)`, which is `Foo box`, and `V[Foo iso] iso` is `box->(Foo iso)`, which is `Foo tag`. Code that relied on the capability replacing the viewpoint, such as using `V[Foo val] ref` as a `ref` or `V[Foo iso] iso` as an `iso`, no longer compiles. A method call on a value of such a type now requires the capability that the alias gives, viewpoint included.

Before:

```pony
type V[X] is box->X

class Foo

primitive P
  fun f(a: V[Foo val] ref): Foo ref => a
```

After:

```pony
type V[X] is box->X

class Foo

primitive P
  fun f(a: V[Foo val] ref): Foo box => a
```

A viewpoint in a type argument still works as before: the alias's capability replaces what it gives. `Id[box->Foo ref] iso` is `Foo iso`.

## Fix type alias capabilities that let a `box` method mutate its fields

With `type Id[X] is X`, a method `fun box h(): Id[this->Foo ref] ref => f` compiled and returned the field `f` as a `ref`, even when called on a `val` object. A local `let w: Id[this->Foo ref] ref = f` in a `box` method could call `ref` methods on `w` in the same way. Both let a program mutate a `val` object.

`Id[this->Foo ref] ref` is now `Foo ref` inside the method as well as for its callers, so `ponyc` rejects returning or assigning a `box` field as one.

## Fix a compiler crash on a type alias nested in a use of the same alias

With `type Id[X] is X`, a type such as `Id[Id[U8]]` or `Id[Id[A]] val` crashed `ponyc` with `compiler internal error: PASS_TYPEALIAS_RECURSION let an alias-only cycle through`. These types are valid, and `ponyc` now compiles them.

## Fix capability changes lost on values of a type parameter's type

`ponyc` accepted some generic code that broke Pony's reference capability guarantees. When a value's type was a type parameter, these operations changed the value's capability during type checking:

- `consume` with a capability, such as `consume val` or `consume tag`;
- `recover`, with or without a capability;
- `.>` method chaining;
- reading, inside a `recover` block, a variable declared outside it;
- calling a constructor on the type parameter.

The compiled program then used the type argument's capability instead. An `iftype` check could also undo the change. As a result, a program could mutate a `val` object that another actor was reading, or hold two `iso` references to the same object. For example, this program compiled, and the match on `A ref` changed an object that was `val`:

```pony
class A
  var n: U64 = 0
  fun ref set(v: U64) => n = v

actor Main
  fun sneak[T: A iso](x: T) =>
    let y = consume val x
    let v1 = y
    let v2 = y
    match consume v1
    | let r1: A val =>
      match consume v2
      | let r2: A ref => r2.set(42)
      end
    end

  new create(env: Env) =>
    sneak[A iso](recover iso A end)
```

`ponyc` now keeps each of these changes, both when it type-checks the generic code and when it compiles it for a type argument. The program above is rejected at the `A ref` match. Inside an `iftype` body, the value keeps the capability that the `consume`, `recover` or other operation gave it.

Some valid generic code that `ponyc` rejected with `the subtype has no constraint` now compiles. For example:

```pony
fun f[T: A iso](x: T): A val => consume val x
```

A value of a type parameter's type, read through a viewpoint, is also accepted where every capability in its constraint gives a member of the expected union. With `T: (A iso | B val)`, a field `t: T` read in a `val` method is an `A val` or a `B val`, so this now compiles:

```pony
class H[T: (A iso | B val)]
  var t: T
  new create(t': T) => t = consume t'
  fun val get(): (A val | B val) => t
```

A field whose type is a type parameter is also read more precisely through a method's receiver. With a field `f: T` and `T: A ref`, this now compiles:

```pony
fun box get(): A box => f
```

## Check generic code against every capability a type parameter's value can have

Generic code is now checked against the capability each type argument would give a value, as the same code with a concrete type already was. Some generic code that compiled before is now rejected.

A match on a field whose type is a type parameter is checked against what the method's receiver gives. With a field `f: T` and `T: A ref`, `f` is an `A box` inside a `box` method. A case that matched it against `A ref` compiled, and with `A ref` as the type argument it gave a `ref` to a field of an object the method could only read. That case is now rejected:

Before:

```pony
fun box get(): A ref ? =>
  match f
  | let r: A ref => r
  else error
  end
```

After:

```pony
fun box get(): A box => f
```

An `as` on such a field is checked the same way. With `T: (A iso | B val)`, `f` is an `A tag` or a `B val` inside a `box` method. An `f as (A val | B val)` is now rejected with `this capture violates capabilities`, because no match can turn an `A tag` into an `A val`. Before, it compiled, and it succeeded only when the type argument was `B val`. Match only the cases that can succeed:

Before:

```pony
fun box get(): (A val | B val) ? => f as (A val | B val)
```

After:

```pony
fun box get_b(): B val ? =>
  match f
  | let b: B val => b
  else error
  end
```

A viewpoint over a type parameter, used as a type argument, is checked against the constraint for every capability it can have. With `T: A #read`, `trn->T` is a `trn` when `T` is `ref`, so it no longer satisfies a constraint of `A #read`, just as `A trn` doesn't:

Before:

```pony
primitive H[T: A #read]
primitive G[T: A #read]
  fun g(x: trn->T) => H[trn->T]
```

After, use a viewpoint that stays within `#read`, such as `box`:

```pony
primitive G[T: A #read]
  fun g(x: box->T) => H[box->T]
```

A `consume` or `recover` of a value seen through a viewpoint over a type parameter is checked against what the viewpoint gives. With `T: A #read`, consuming an `iso->T` gives a `tag` when `T` is `A box`, so it can't be recovered to `val`. This compiled, and with `T` as `A box` it made a `val` from an object that a `ref` could still change:

Before:

```pony
class C[T: A #read]
  fun go(z: iso->T): A val => recover val consume z end
```

After, recover it only to what the viewpoint gives:

```pony
class C[T: A #read]
  fun go(z: iso->T): A tag => recover tag consume z end
```

A value made by calling a constructor on a type parameter keeps the constructor's capability. With `T: A ref` and a constructor `new iso make()`, `T.make()` is an `iso`. A lambda that captures it with `consume` reads the captured field as a `tag`, so using it as an `A ref` is now rejected, as it is with `A.make()`:

Before:

```pony
fun f[T: A ref]() =>
  let y = T.make()
  let l = {ref()(y = consume y) => let w: A ref = y}
```

After, declare the constructor `new ref make()` if callers need a `ref`.

## Fix FilePath.remove and Directory.remove following a symlink put in place of a directory

On Linux, the BSDs and macOS, `FilePath.remove` and `Directory.remove` checked each name in a directory tree and then opened it again by name to remove its contents. If another user who can write to that tree replaced a directory with a symlink between those two steps, the removal followed the symlink and deleted the contents of the directory it pointed to, with your program's permissions. Now the removal never follows a symlink at a name it removes. Windows is unchanged.

## Directory.remove resolves its target by the text of the path

On Linux and the BSDs, `Directory.remove` now resolves `..`, a trailing `/` and a trailing `/.` in its target by the text of the path, as macOS already did. A target that names the directory itself now returns false and removes nothing on Linux, the BSDs and macOS.

```pony
// d holds a file; link is a symlink to another directory; x is a directory.
let dir = Directory(d)?

dir.remove(".")
// Before: Linux and the BSDs emptied d and returned false; macOS removed d.
// Now: returns false and removes nothing.

dir.remove("link/")
// Before, on Linux and the BSDs: returned false and kept the link.
// Now: removes the link and returns true.

dir.remove("x/.")
// Before, on Linux and the BSDs: emptied x and returned false.
// Now: removes x and returns true.
```

## FilePath.remove and Directory.remove stop 128 levels down

On Linux, the BSDs and macOS, `FilePath.remove` and `Directory.remove` now stop at a directory 128 or more levels below the path they remove. They return false, and the parts of the tree they already removed stay removed. Before, the only limit was the system's maximum path length, which on Linux allowed about 2,000 levels of one-character names. To remove a deeper tree, remove its lower parts first.

```pony
// tree holds a chain of 130 nested directories.
tree.remove()
// Before: removed the whole chain and returned true.
// Now: returns false; the directories 128 or more levels down stay.
```

## Fix Count and VariableSize silently truncating lengths above 65535

`Count` and `VariableSize` in `binary_codec` hard-coded `U16` as the wire type for their length and count fields. Encoding an array longer than 65535 elements or a body larger than 65535 bytes silently truncated the value via `.u16()`, producing a valid-looking message with the wrong count or size on the wire.

Both codecs now guard against overflow on encode and decode, returning `EncodeViolation` or `MalformedData` instead of silently truncating.

## Generalize Count and VariableSize length type parameter

`Count` and `VariableSize` in `binary_codec` now take a second type parameter `L: UnsignedInteger[L] val` for the wire width of the count or size field. Previously both hard-coded `U16`.

Before:

```pony
let codec = Count[U32](U16BE, U32BE)
let codec2 = VariableSize[Array[U8] val](U16BE, BytesRest)
```

After:

```pony
let codec = Count[U32, U16](U16BE, U32BE)
let codec2 = VariableSize[Array[U8] val, U16](U16BE, BytesRest)
```

Use a wider type when the protocol's count or size field exceeds 16 bits:

```pony
let codec = Count[U32, U32](U32BE, U32BE)
```

## Fix C shims that include ponyassert.h

C shims that include `ponyassert.h` now compile with an installed compiler. Compilation previously failed because a required header was missing from the installation.

## Apply runtime tracing category changes to ASIO

Runtime tracing category changes now apply to the ASIO thread as well as worker and pinned schedulers. Previously, ASIO retained its startup categories, so enabling a category at runtime could omit ASIO events and disabling or replacing a category could leave ASIO events enabled.

## Fix compilation failure on OpenBSD and DragonFly BSD

ponyc failed to compile on OpenBSD and DragonFly BSD because the runtime's `ponyint_futimesat` wrapper called `futimesat`, which only exists on Linux and FreeBSD. The wrapper now uses `utimensat`, available on all supported platforms.

## Rename `ponyint_futimesat` to `ponyint_utimensat`

`ponyint_futimesat` has been renamed to `ponyint_utimensat`. Code that calls it via FFI must update the function name.

## Add Nix flake package for x86-64 Linux

ponyc can now be built and installed as a Nix flake package. `nix build .#ponyc` produces an installation that includes ponyc and all language tools (pony-lsp, pony-lint, pony-doc, pony-dep, pony-agent-server). Programs compiled by the installed ponyc link against libraries in the Nix store. A development shell for building ponyc from source is available via `nix develop`.

## Fix MultipartFormData header injection via CR and LF in names and content types

`MultipartFormData` wrote CR and LF from field names, filenames, and content types directly into part headers. An attacker who controlled a name, filename, or content type passed to `field()` or `file()` could inject extra headers into a part or end the part's header block early, moving attacker-controlled text into the part body.

Names and filenames are now percent-encoded following WHATWG (`%22` for `"`, `%0D` for CR, `%0A` for LF). `file()` rejects content types that contain CR or LF.

## MultipartFormData uses WHATWG percent-encoding; file() is now partial

`MultipartFormData` name and filename escaping has changed from backslash escaping (`\"`, `\\`) to WHATWG percent-encoding (`%22` for `"`, `%0D` for CR, `%0A` for LF). Backslash is no longer escaped — it passes through unchanged, matching what browsers send.

`file()` is now partial. It errors if the content type contains CR or LF, which would allow header injection. Callers must handle the error:

Before:

```pony
form.file("f", "photo.jpg", "image/jpeg", data)
```

After:

```pony
form.file("f", "photo.jpg", "image/jpeg", data)?
```

## Fix `FilePath.from` letting `..` escape a `//` base path

`FilePath.from` accepted `..` paths that escaped the base directory when the base path started with exactly `//` and had one or two components after it (e.g., `//srv/www`). On Linux, where `//` resolves to `/`, the returned `FilePath` carried the base's capabilities but pointed outside the base. Every `Directory` method that takes a relative path had the same escape.

Paths starting with `//` followed by fewer than two valid components (e.g., `//host/` with a trailing slash and no share name) were also accepted as network volumes. They are now rejected, and the leading `//` collapses to `/` during cleaning.

`FilePath.from` now rejects any cleaned path that still contains a `..` component.

## Fix TLS hostname verification accepting prefix matches

`X509.valid_for_host` accepted a certificate whose name was a byte-prefix of the hostname. A certificate for `example.co` passed verification for `example.com`, and `*.example.co` passed for `www.example.com`. The wildcard branch also accepted `*.com` for `foo.com` and `*.example.com` for `.example.com` (empty label).

The function also checked the common name when DNS SANs were present, and matched IP hosts against DNS SANs instead of iPAddress SANs only.

All of these are now rejected. Hostname matching follows RFC 6125: exact names require equal length, wildcards match a single non-empty label with at least two domain levels after `*.`, the CN is skipped when DNS SANs exist, and IP hosts match only iPAddress SANs.

Code that relies on `X509.valid_for_host` or `X509.all_names` through the public API is unaffected — `all_names` still returns all certificate names as before. Code that called `valid_for_host` and happened to connect through a verifying client to a server whose certificate was only a prefix match will now see `SSLAuthFail` where it previously saw `SSLReady`.

## Fix set and map generators silently returning fewer than `from` elements

The `set_of`, `set_is_of`, `map_of`, `map_is_of`, `persistent_set_of`, `persistent_set_is_of`, `persistent_map_of`, and `persistent_map_is_of` generators could return a collection smaller than `from` when the element generator couldn't produce enough distinct values. The generators now error instead, which the property runner retries and then fails visibly.

## Fix PonyTest regression database collisions between properties

The PonyTest regression database mapped different property names to the same file in two cases: names containing a literal `#` (e.g., `x#2` collided with the second stored failure of `x`), and names differing only in case (`Foo` and `foo` mapped to the same file). A property could replay another property's stored regressions, report false "stored regression still fails" errors, or delete another property's regression files.

Property names are now encoded so that `#` and uppercase letters produce distinct filenames.

## PonyTest regression database encoding has changed

Existing `.ponytest/` regression files from the old encoding are not migrated. They become orphaned, and any stored regressions will be rediscovered on the next failing run. Delete your `.ponytest/` directory to clean up orphaned files.

## Fix `Path.rel` producing wrong results for cross-volume `//` paths on non-Windows

`Path.rel` silently returned a wrong relative path when called with two `//` network paths on different volumes (e.g., `Path.rel("//host1/share1/a", "//host2/share2/b")`). Joining the result back produced a path on the first volume, not the second. The call now correctly errors when the two paths have different volumes, matching the existing behavior on Windows.

## Fix `Generators.utf32_codepoint_string` hanging on all-surrogate code-point generators

`Generators.utf32_codepoint_string` looped forever when its code-point generator produced only surrogates (0xD800-0xDFFF). A generator that produced mostly surrogates was slow in proportion to the surrogate fraction. The loop now errors after 100 consecutive invalid draws, matching `Generator.filter`.

`Generators.unicode` and `Generators.unicode_bmp` are unaffected — their code-point generators produce only valid values.

## `Generators.utf32_codepoint_string` now rejects values above 0x10FFFF

`Generators.utf32_codepoint_string` previously passed values above 0x10FFFF to `String.push_utf32`, which silently replaced them with U+FFFD. These values are now rejected and redrawn, the same as surrogates. After 100 consecutive rejected draws for a single code point, the generator errors.

Code that passed a code-point generator whose range extends above 0x10FFFF will now see errors where it previously produced strings containing U+FFFD. To generate valid Unicode strings, use `Generators.unicode` or `Generators.unicode_bmp`, which produce only valid code points.

## Fix NaN target score replacing the best entry in PonyCheck's target pool

`PropertyHelper.target` accepted NaN scores, which silently replaced the best entry in the target pool. Once a NaN was stored, the next score of any value replaced it, losing the original best choice sequence. A scoring function that returned `0/0` or the difference of two infinities was enough to break targeting for that label.

A NaN score now fails the property with a diagnostic message naming the label. Infinite scores are unaffected — they compare normally.

## Fix Generators.f64 and f32 producing NaN with infinite bounds

`Generators.f64` and `Generators.f32` returned NaN when either bound was infinite. With one infinite bound, roughly half the output was NaN and the rest was the infinite bound itself; no finite value was ever produced. `Generators.f64` and `f32` now error on infinite bounds, the same as they already do on NaN bounds.

`Randomness.f64` and `Randomness.f32` had the same underlying problem. Because these methods are non-partial, infinite bounds are clamped to the largest finite value rather than raising an error.

Targeted testing (`PropertyHelper.target`) over `Generators.f64(-F64.max_value(), F64.max_value())` also produced NaN. Full-range float generators now work correctly with targeted testing.

## Fix `XorOshiro128Plus(0, 0)` and `XorShift128Plus(0, 0)` producing only zeros

`XorOshiro128Plus(0, 0)`, `XorOshiro128StarStar(0, 0)`, and `XorShift128Plus(0, 0)` returned 0 from every call to `next()`. An all-zero state is a fixed point of xorshift-family generators: every output is zero and the state never advances. The constructors now remap `(0, 0)` through SplitMix64.

## Fix pony_test `Randomness` producing degenerate sequences for seed 0

`Randomness(seed)` passed the seed directly as half the PRNG state with the other half zero. `Randomness(0)` produced a generator stuck at zero, and small seeds produced biased early output. The constructor now seeds through SplitMix64, producing well-distributed state from any input. Existing `.ponytest/` regression files are unaffected — they store choice sequences, not seeds — but a pinned seed value produces a different sequence than before.

## Fix identical NaN property failures reported as distinct

Property tests using float generators that produce NaN reported each failure as a new one, even when the failures were identical. The equality check compared floats with `==`, which returns false when either operand is NaN, so identical failure sequences containing NaN were never recognized as duplicates.

Float choices are now compared by their bit patterns. Two choices with the same bits are equal regardless of NaN, and `-0.0` and `0.0` are now distinct because they have different bits.

## Fix property-test shrinker counting identical candidates as reductions

The property-test shrinker accepted candidates identical to the current baseline, counting each as a reduction. When a shrink pass produced the same value repeatedly, the budget drained without the value changing, and the "after N shrinks" count in the failure message reflected attempts rather than actual reductions.

The shrinker now rejects candidates identical to the current baseline and terminates stalled binary searches that cannot make progress.

## Fix `Generators.frequency` over-weighting the first entry

`Generators.frequency` in `pony_test` picks a value from a weighted set of generators. It over-weighted its first entry — a first entry with weight 0 was chosen when it should never have been, and all other entries were skewed toward the first entry by one extra share of the total weight.

Each entry is now chosen with probability `weight / weight_sum`. Entries with weight zero are never chosen. When all weights are zero, `generate` errors.

Saved regression inputs that used `frequency` may replay differently. Delete `.ponytest/` and let regressions be rediscovered on the next failing run.

## Fix collection generator length distribution regression

Collection generators (`array_of`, `seq_of`, `set_of`, `map_of`, `byte_string`, `utf32_codepoint_string`, and their variants) produced sizes averaging 1 above `from`, regardless of `to`. `array_of(u8(), 0, 100)` produced an empty array half the time and almost never produced one longer than 14 elements. The `to` bound had no practical effect on the distribution.

Sizes are now uniformly distributed on `[from, to]`, matching the behavior through 0.70.x.

`Randomness.biased_bool(numerator, denominator)` is now available for custom generators that use the boolean-per-element pattern and need to control their size distribution.

```pony
let cont = rnd.biased_bool(remaining, remaining + 1)
```

## Fix float shrinking stopping short of the target

The property-testing shrinker binary-searched float choices toward zero by halving the distance each step. Three things went wrong.

Finite values took about 1050 accepted steps to reach zero, against the default budget of 100. Shrinking stopped at a tiny nonzero value, and distinct failures that should have deduplicated into one were reported separately.

Infinite values produced infinite midpoints (`inf / 2 = inf`), so the search made no progress and consumed the entire budget.

NaN values were skipped entirely. Pony's ordered `!=` returns false when either operand is NaN, so the entry check `value != target` evaluated to false and the shrinker never tried to shrink the NaN choice.

The shrinker now tries the target value directly before binary-searching. When the property still fails at the target, shrinking reaches it in one step. For infinite and NaN baselines, where the binary search cannot make progress, the direct attempt is the only path that works. The binary search also stops when it computes a non-finite midpoint.

## Fix http_client sending bare CR and LF from Location headers into redirect requests

The response parser in `http_client` kept bare CR, bare LF, and NUL bytes inside parsed header values. A server's `Location` header containing a bare LF could inject extra headers into the redirect request the client sent next, because the LF ended the request line and the bytes after it became headers on the wire.

The parser now replaces bare CR, bare LF, and NUL with SP in header field values, header names, and the status line reason phrase.

## Fix Format.int with FormatUTF32 ignoring width, fill, and align

`Format.int` with `FormatUTF32` returned the bare character and ignored `width`, `fill`, and `align`. Padding and alignment are now applied.

## Fix `Path.rel` returning wrong results when the base is `"."` or `""`

`Path.rel(".", "a")` returned `"../a"` instead of `"a"`. Any base that cleaned to `"."` (including `""`) produced the same wrong result — the relative path gained a spurious `../` prefix. The documented contract `Path.join(to, Path.rel(to, target)) == target` failed for every target other than `"."` itself.

## Reject dot segments in `URIBuilder.append_path_segment`

`URIBuilder.append_path_segment` now rejects `.` and `..` segments. `build()` returns `InvalidDotSegment` when either was appended.

No percent-encoding preserves `.` or `..` as literal path segments — RFC 3986 §6.2.2.2 normalizes `%2E` back to `.` before dot-segment removal runs. An appended `..` caused `NormalizeURI` and `ResolveURI` to remove the preceding segment, which is path traversal when segments come from untrusted input.

`set_path` is unaffected — it accepts the full path as-is, and dot segments in a complete path are the caller's responsibility.

`URIBuildError` gains the `InvalidDotSegment` variant. Exhaustive matches on `URIBuildError` must add a case for it:

Before:

```pony
match \exhaustive\ builder.build()
| let u: URI val => use(u)
| let e: URIBuildError val => handle(e)
end
```

After (if matching individual error types):

```pony
match \exhaustive\ builder.build()
| let u: URI val => use(u)
| let _: InvalidScheme val => // ...
| let _: InvalidDotSegment val => // ...
| let e: URIParseError val => // ...
end
```

Callers who match `URIBuildError` as a single arm are unaffected.

## Fix cli `CommandSpec` accepting empty command names and names starting with `-`

`CommandSpec.parent` and `CommandSpec.leaf` accepted empty command names and names starting with `-`. A subcommand with either kind of name could not be invoked from a command line: the parser treated `-x` as a short option and an empty name matched nothing.

Both constructors now error on empty names and names starting with `-`.

## cli `CommandSpec` now requires command names to start with a letter

`CommandSpec.parent` and `CommandSpec.leaf` accepted command names starting with a digit or underscore (e.g., `1abc`, `_a`). These names worked as subcommands but didn't match the documented grammar (`alphanum_word ::= alphachar(alphachar | numchar | '_' | '-')*`).

Both constructors now enforce the documented grammar: the first character must be a letter (`[A-Za-z]`). Programs that create a `CommandSpec` with a name starting with a digit or underscore will get an error from the partial constructor where they didn't before.

## Fix JSONPath parser accepting integers outside RFC 9535 range

The JSONPath parser accepted integers outside the ±(2^53-1) range required by RFC 9535 §2.1 for indices and slice bounds. Values between 2^53 and 2^63-1 were silently accepted, and values above 2^63-1 produced misleading error messages that pointed at the wrong part of the expression rather than the out-of-range integer.

The parser now rejects integers outside ±(2^53-1) in indices, slice bounds, and filter singular-query indices with a clear diagnostic. Integer literals in filter comparisons are unchanged — they are compared against JSON data values, not used for path processing, so only I64 overflow is rejected there.

## Fix Format AlignCenter with a multibyte fill character dropping right-hand padding

`Format.apply` with `AlignCenter` and a fill character that takes more than one byte in UTF-8 produced too little padding. The left fill was correct, but the right fill was missing or short. Padding is now symmetric.

## Fix Random.int and Random.int_unbiased for U128 bounds above 2^64

`Random.int[U128]` and `Random.int_unbiased[U128]` produced wrong results when the bound exceeded `U64.max_value()`. `int` never returned values at or above 2^64. `int_unbiased` confined results to the low 64 bits of the bound, so a bound of 2^64 always returned 0 and a bound of 2^64 + 5 only returned values in [0, 5).

Both methods now return correct results for U128 bounds that exceed U64 range.

## Fix http_client sending Content-Length alongside a caller-set Transfer-Encoding

When a request had a body and the caller set `Transfer-Encoding`, the library still added a `Content-Length` header. RFC 9112 section 6.2 forbids sending both. The automatic `Content-Length` is now suppressed when `Transfer-Encoding` is already present.

## Fix `Path.split` and `Path.dir` dropping the root from absolute paths

`Path.split("/a")` returned `(".", "a")` instead of `("/", "a")`, and `Path.dir("/a")` returned `"."` instead of `"/"`. The root separator was lost from any path whose last component sat directly under the root — `/a`, `/`, and the volume root of `//host/share` paths. `Path.split("//h/s")` returned `("/h", "s")` instead of `("//h/s", "")`.

## Fix `ParseURIAuthority` accepting `:::` before an embedded IPv4 address

`ParseURIAuthority`, `ParseURI`, and `URIBuilder.build` accepted IPv6 literals where `:::` preceded an embedded IPv4 address — `[:::1.2.3.4]` and `[1:::1.2.3.4]`. These are invalid: `:::` never appears in an IPv6 address. The same literals without the embedded IPv4 address (`[:::1]`, `[1:::2]`) were already rejected.

## Fix File/CreateFile callers leaving stale tails when writing shorter content

Several callers opened existing files with `File(path)` or `CreateFile(path)` and wrote from position 0 without truncating first. When new content was shorter than old content, the tail of the old data remained in the file. Affected callers: readline history saving, the pony_test regression database, pony-doc output files, and the mandelbrot benchmark.

Each caller now truncates the file with `set_length(0)` before writing.

## Fix Iter.nth and Iter.find to error when n is 0

`Iter.nth` and `Iter.find` count positions from 1. Calling `nth(0)` returned the first element instead of raising an error, making it behave identically to `nth(1)`. Calling `find(predicate, 0)` wrapped its internal counter to `USize.max_value()`, exhausted the iterator, and then raised.

Both methods now error immediately when `n` is 0.

## Remove unused `separator` parameter from `Path.split`

`Path.split` accepted a `separator` parameter that the implementation ignored — the function always used the platform's path separator regardless of the value passed. The parameter has been removed.

Code that passed a separator explicitly no longer compiles:

```pony
// Before
(let head, let tail) = Path.split(my_path, "/")

// After
(let head, let tail) = Path.split(my_path)
```

## Fix `Iter.intersperse` looping forever when `n` is 0

`Iter.intersperse(value, 0)` looped forever.

`intersperse` now treats `n == 0` as `n == 1`, matching `step_by`.

## Fix `Pbkdf2Sha256` raising on LibreSSL when the password is an empty `Array[U8]`

`Pbkdf2Sha256` raised an error on LibreSSL when the password was an empty `Array[U8]`. An empty password is valid in PBKDF2, and the same call with `""` as the password returned the correct key. On OpenSSL the empty `Array[U8]` already worked. The derivation now succeeds on both backends regardless of which empty type is used.

## Fix FrameDecoder looping forever on sub-byte frames and misplacing non-byte-aligned frames

`FrameDecoder` advanced its position in whole bytes. A codec whose frame size was not a multiple of 8 bits triggered one of two failures: frames of 1 to 7 bits caused an infinite loop because the byte offset never moved, and longer frames like 12 bits lost the sub-byte remainder on each advance, decoding every frame after the first from the wrong position.

`FrameDecoder` now tracks its position in bits and carries a sub-byte offset across `received()` calls.

## Fix http_client treating partial Transfer-Encoding matches as chunked

The http_client response parser matched "chunked" as a substring of the Transfer-Encoding header value. A value like `notchunked` or `chunked, gzip` was incorrectly parsed as chunked transfer encoding. The parser now correctly identifies `chunked` only when it appears as the final transfer coding, per RFC 9112 §6.3.

HTTP/1.0 responses with a Transfer-Encoding header are now handled as close-delimited, per RFC 9112 §6.1. Previously, `Transfer-Encoding: chunked` on an HTTP/1.0 response would attempt chunked decoding.

When Transfer-Encoding is present but the final coding is not `chunked`, Content-Length is now correctly ignored, per RFC 9112 §6.3 item 3.

## Fix http_client request builder appending a second `?` when the path already has a query string

When the path passed to `Request.get` (or any other request method) already contained a query string, calling `.query()` produced a malformed path with two `?` markers. For example, `Request.get("/s?x=1").query("q", "v")` built the path `/s?x=1?q=v` instead of `/s?x=1&q=v`. Builder parameters are now appended with `&` when the path already contains a query string.

## Fix Path.clean stripping trailing separator from volume roots

`Path.clean` stripped the trailing separator from Windows drive roots and network share roots. `clean("C:/")` produced `"C:"` and `clean("//host/share/")` produced `"//host/share"`, even though both are root directories whose trailing separator should be preserved.

`Path.split`, `Path.dir`, and `Path.join` all call `clean` internally, so the same stripping affected round-trips through those functions. `Path.join(Path.split("C:/a"))` produced `"C:a"` instead of `"C:/a"` because `split` returned `("C:", "a")` as the head.

Root directories now keep their trailing separator, matching the documented behavior: "The result will have no trailing slash unless it is a root directory."

## Fix `ParseFormURLEncoded` producing spurious pairs from empty `&`-separated sequences

`ParseFormURLEncoded` turned every `&`-delimited slice into a key-value pair, including empty slices. A leading, trailing, or doubled `&` produced a spurious `("", "")` pair: `"a=1&"` parsed to two pairs instead of one, and `"&&"` parsed to three empty pairs instead of zero. `URI.query_params()` had the same problem because it calls `ParseFormURLEncoded` directly.

Empty sequences are now skipped, matching the WHATWG URL Standard §5.1 step 3.1. A bare `=` still produces `("", "")` because it is not an empty sequence.

## cli integer options and args now accept only decimal digits

`OptionSpec.i64`, `OptionSpec.u64`, `ArgSpec.i64`, and `ArgSpec.u64` accepted hex prefixes (`0x10`, `0xff`), binary prefixes (`0b101`), and underscores (`1_000`, `_1`) in integer values. The documented grammar allows only an optional `-` followed by decimal digits. These inputs now produce a `SyntaxError`.

Programs that pass hex, binary, or underscore-containing values to integer options or arguments will see parse errors where they previously got a numeric result.

Before:

```pony
// All of these parsed successfully
CommandParser(cs).parse(["app"; "--count=0x10"])  // 16
CommandParser(cs).parse(["app"; "--count=0b101"]) // 5
CommandParser(cs).parse(["app"; "--count=1_000"]) // 1000
```

After:

```pony
// All of these are now SyntaxError
CommandParser(cs).parse(["app"; "--count=0x10"])
CommandParser(cs).parse(["app"; "--count=0b101"])
CommandParser(cs).parse(["app"; "--count=1_000"])

// Decimal digits still work
CommandParser(cs).parse(["app"; "--count=16"])   // 16
CommandParser(cs).parse(["app"; "--count=5"])    // 5
CommandParser(cs).parse(["app"; "--count=1000"]) // 1000
```

## Fix http_client omitting port from Host header regardless of scheme

`http_client` omitted the port from the `Host` header whenever it was `"80"` or `"443"`, regardless of the connection's scheme. An HTTP request to port 443 sent `Host: h` instead of `Host: h:443`, telling the server the port was 80. An HTTPS request to port 80 sent `Host: h` instead of `Host: h:80`, telling the server the port was 443.

The port is now omitted only when it is the default for the connection's scheme: 80 for HTTP, 443 for HTTPS.

## Fix FrameDecoder repeating the same MalformedData error on every received() call

`FrameDecoder` in the `binary_codec` package wraps a `Codec` for use with TCP stream framing — it buffers incoming data across `received()` calls and extracts decoded frames. When a codec returned `MalformedData`, the decoder reported the error but kept the malformed bytes in its buffer. Every subsequent `received()` re-decoded the same bad data and reported the same error. No subsequent frame was ever decoded.

The decoder now discards its buffer after reporting `MalformedData`. The next `received()` starts fresh.

## NormalizeIRI and IRIEquivalent now reject illegal literal non-ASCII characters

IRIs (Internationalized Resource Identifiers, RFC 3987) extend URIs with non-ASCII characters. `NormalizeIRI` normalizes an IRI so that equivalent forms compare equal, and `IRIEquivalent` tests whether two IRI/URI forms refer to the same resource. Both now return `InvalidIRILiteral` when an input contains literal non-ASCII characters that RFC 3987 does not allow: `iprivate` codepoints outside the query component, bidi formatting characters, C1 controls, noncharacters, and invalid UTF-8 byte sequences.

Previously, `NormalizeIRI` accepted these inputs and produced a wrong result — a normalized form that preserved illegal literal bytes unchanged. `IRIEquivalent` compared this against a correctly percent-encoded form and returned `false` instead of indicating an error. `IRIEquivalent(x, x)` returned `true` for such inputs, hiding the problem entirely.

Both return types gain the `InvalidIRILiteral` variant. Exhaustive matches must add a case for it:

Before:

```pony
match \exhaustive\ NormalizeIRI(u)
| let n: URI val => use(n)
| let e: InvalidPercentEncoding val => handle(e)
end
```

After:

```pony
match \exhaustive\ NormalizeIRI(u)
| let n: URI val => use(n)
| let e: InvalidPercentEncoding val => handle(e)
| let e: InvalidIRILiteral val => handle(e)
end
```

The same change applies to `IRIEquivalent`. Callers who match the error types as `(InvalidPercentEncoding val | InvalidIRILiteral val)` in a single arm can handle both uniformly.

## Fix binary_codec silently dropping fields at non-byte-aligned positions

Encoding a byte-aligned codec (`U16LE`, `U32LE`, `U64LE`, `U128LE`, `Bytes`, `BytesRest`, `Literal`, or `VariableSize`) after a sub-byte field silently produced output with the byte-aligned field missing. A `Seq` whose first element was `BitsU8(4)` and second was `U16LE` encoded only the 4-bit prefix; the 16-bit value was dropped with no error.

Decoding the same codecs at a non-byte-aligned offset returned `MalformedData`, even when the data was present. `U8Codec`, `I8Codec`, and `U128BE` had the same decode restriction despite their encoders already working at any offset.

All codecs now encode and decode at any bit offset.

## cli float options and args now accept only decimal notation

`OptionSpec.f64` and `ArgSpec.f64` accepted scientific notation (`1e5`, `1.5e-3`), infinity and NaN literals (`Inf`, `NaN`), hex floats (`0x1.0p10`), leading whitespace (`  42`), and bare-dot forms (`.5`, `5.`). The documented grammar allows only an optional `-`, decimal digits, and an optional `.` followed by more decimal digits. These inputs now produce a `SyntaxError`.

Programs that pass scientific notation, infinity, NaN, hex floats, or bare-dot values to float options or arguments will see parse errors where they previously got a numeric result.

Before:

```pony
// All of these parsed successfully
CommandParser(cs).parse(["app"; "--ratio=1e5"])      // 100000.0
CommandParser(cs).parse(["app"; "--ratio=Inf"])       // inf
CommandParser(cs).parse(["app"; "--ratio=.5"])        // 0.5
CommandParser(cs).parse(["app"; "--ratio=0x1.0p10"])  // 1024.0
```

After:

```pony
// All of these are now SyntaxError
CommandParser(cs).parse(["app"; "--ratio=1e5"])
CommandParser(cs).parse(["app"; "--ratio=Inf"])
CommandParser(cs).parse(["app"; "--ratio=.5"])
CommandParser(cs).parse(["app"; "--ratio=0x1.0p10"])

// Decimal notation still works
CommandParser(cs).parse(["app"; "--ratio=100000.0"])  // 100000.0
CommandParser(cs).parse(["app"; "--ratio=0.5"])       // 0.5
CommandParser(cs).parse(["app"; "--ratio=1024.0"])    // 1024.0
```

## Fix http_client crashing or misrouting on cross-origin redirects

Cross-origin HTTP redirects through `RedirectFollower` crashed over HTTPS and silently sent the follow-up request on the wrong connection over HTTP. The old connection is now closed immediately before the new one is created, so late events from the old socket cannot reach the new connection.

## Fix cli `OptionSpec` and `ArgSpec` accepting unvalidated names

`OptionSpec` and `ArgSpec` constructors accepted any string as a name — empty strings, strings starting with `-` or a digit, and strings containing characters outside the documented grammar. An empty option name produced a bare `--` in help output and couldn't be parsed from a command line.

Both classes now validate names with the same rule as `CommandSpec`: the first character must be a letter, and the rest may be letters, digits, hyphens, or underscores.

## cli `OptionSpec` and `ArgSpec` constructors are now partial

All `OptionSpec` and `ArgSpec` constructors (`bool`, `string`, `i64`, `u64`, `f64`, `string_seq`) now validate names and error on invalid ones. Callers must add `?`:

Before:

```pony
OptionSpec.bool("flag", "A flag" where default' = false)
ArgSpec.string("file", "Input file")
```

After:

```pony
OptionSpec.bool("flag", "A flag" where default' = false)?
ArgSpec.string("file", "Input file")?
```

Programs that construct options or args inside a `try` block for `CommandSpec.leaf` or `CommandSpec.parent` (which are already partial) only need the added `?`.

## Fix `Path.is_abs` treating bare drive letters as absolute on Windows

`Path.is_abs("C:")` returned `true` on Windows, but `C:` is drive-relative — it refers to the current directory on drive C, not the root. `C:/` is the absolute form. `Path.abs("C:")` returned `"C:"` instead of joining with the working directory, and `Path.join(base, "C:")` returned `"C:"` instead of appending it as a relative component.

A drive letter is now absolute only when followed by a separator: `C:/` and `C:\` are absolute, `C:` and `C:foo` are not.

## Fix HashMap performance degradation under insert/remove churn

`HashMap` and `HashSet` operations slowed progressively when entries were repeatedly inserted and removed. A map that sustained insert/remove churn eventually took hundreds of times longer per lookup than a map of the same size that was only inserted into. The degradation was permanent — only clearing and repopulating the map recovered normal speed.

Lookups, insertions, and removals now run in constant expected time regardless of how many entries have been added and removed over the map's lifetime.

## Fix http_client accepting malformed status codes with extra characters

The `http_client` response parser accepted status lines where extra characters followed the three-digit status code. `HTTP/1.1 2000 OK` silently parsed as status 200 with reason phrase `0 OK`. The parser now rejects any status line where the byte after the three digits is not a space or the end of the line.

## Fix Path.clean treating drive-relative paths as rooted on Windows

`Path.clean` treated any path with a volume prefix as rooted, including drive-relative paths like `C:foo`. On Windows, `C:foo` is relative to the current directory on drive C, not to the root of C. Because `clean` treated it as rooted, `..` components were silently discarded: `clean("C:../foo")` returned `"C:foo"` instead of the correct `"C:../foo"`, and `clean("C:foo/../bar")` returned `"C:foo/bar"` instead of `"C:bar"`. The bug propagated through `join`, `abs`, `rel`, `split`, and `dir`, which all call `clean`.

## Fix ProcessMonitor writev and printv writing to the child after done_writing

`ProcessMonitor.writev` and `ProcessMonitor.printv` ignored a prior `done_writing()` call when earlier writes were still pending. Data passed to them after `done_writing()` was queued and delivered to the child's STDIN, and STDIN stayed open until that extra data drained. `write` and `print` correctly dropped data after `done_writing()`. All four behaviours now drop writes after `done_writing()`.

## Fix http_client accepting underscores and empty chunk sizes in chunked responses

The `http_client` chunked transfer-encoding parser accepted chunk sizes that contain underscores (`1_0` parsed as 16) and empty chunk sizes before extensions (`;ext` parsed as 0, ending the body). RFC 9112 §7.1 requires `1*HEXDIG` — at least one hex digit and nothing else. The parser now rejects any chunk size that contains a non-hex character or is empty.

The parser also now accepts optional whitespace (SP, HTAB) between the chunk size and the semicolon of a chunk extension, as RFC 9112 §7.1.1 allows.

## Fix Path.abs and Path.rel not resolving drive-relative paths on Windows

`Path.abs("C:foo")` on Windows joined `C:foo` literally onto the process CWD, producing a path like `C:/Users/.../C:foo` instead of resolving `foo` relative to the current directory on drive C. Each drive on Windows can have its own current directory; `C:foo` means "foo relative to the current directory on drive C," which may differ from the process CWD when the process is on a different drive.

`Path.rel` had the same problem with drive-relative arguments. Both are now fixed.

## Fix binary_codec Conditional encoding None as empty when flag is true

`Conditional[A](true, codec).encode(None)` wrote zero bytes and returned success instead of returning `EncodeViolation`. A `Seq` containing the conditional field produced output with the field missing. The decoder expected the field, read subsequent bytes in its place, and either failed with `InsufficientData` or misaligned every field after it.

The encoder now returns `EncodeViolation("Flag is true but value is None")`.

## Fix undefined memory read for overlong paths on Windows

On Windows, `FilePath` creation and `Path.abs` read undefined memory when the resolved path exceeded 260 characters, instead of returning an error. Paths that long are rare on Windows without `\\?\` prefixes, but the runtime now fails cleanly instead of returning garbage.

## Fix http_client rejecting at-limit status lines and chunk sizes on split reads

The `http_client` parser rejected a status line or chunk-size line that was exactly as long as its configured limit when the terminating `\r\n` arrived in a separate read. The incomplete-data size check counted a trailing `\r` as content, making a line that fit the limit appear one byte too long. The same line parsed successfully when the full CRLF arrived in the same read. The parser no longer counts a possible trailing `\r` as content in these checks.

## Fix http_client IPv6 host handling in redirects and Host header

`http_client` did not bracket IPv6 addresses when writing them into URLs or the `Host` header. Three things broke:

- Every redirect from an IPv6 origin failed with `InvalidLocation`, even when the `Location` was an absolute URL to another host.
- Every request to an IPv6 host sent a malformed `Host` header (`Host: ::1:8080` instead of `Host: [::1]:8080`).
- `Origin` constructed with a bracketed host (`Origin(false, "[::1]", "8080")`) never compared equal to one parsed from a URI, so same-origin redirects from that origin were treated as cross-origin.

IPv6 addresses are now bracketed correctly in redirect URLs and the `Host` header, and an `Origin` constructed with a bracketed IPv6 host (e.g. `"[::1]"`) compares equal to one parsed from a URI.

## Fix VariableSize body codec seeing the full buffer instead of the declared size

`VariableSize` in `binary_codec` passed the entire remaining buffer to its body codec instead of limiting it to the declared size. Body codecs that read to the end of their input (`BytesRest`, `Many`) consumed bytes beyond the declared size. A `VariableSize` followed by another field produced `MalformedData` instead of decoding both fields, and `FrameDecoder` could not extract multiple length-prefixed frames from a single chunk. A buffer with a complete size field but an incomplete body also produced `MalformedData` instead of `InsufficientData`.

The body codec now decodes from a view trimmed to the declared size.

## Add mutation testing

The compiler can now instrument a program for mutation testing with `--mutate`. Each instrumented site can be activated at runtime by setting the `PONY_MUTANT_ID` environment variable, replacing one operator with a variant (e.g., `+` with `-`, `==` with `!=`, or `<<` with `<<~`). A `.mutants.json` file lists every instrumented site with its source location, category, and replacement.

Nine mutation categories are available: `aor` (arithmetic operator replacement), `bor` (boolean operator replacement), `ror` (relational operator replacement), `sor` (shift operator replacement), `uoi` (unary operator insertion), `cr` (constant replacement), `rvr` (return value replacement), `vcr` (void call removal), and `amr` (arithmetic mode replacement for integer `/`, `%`, `<<`, and `>>`). RVR can replace a String return value with a fresh empty String, including mutable and isolated results. CR replaces numeric and character literals written in the source code, not values the compiler computes from them. The other categories skip operators whose operands are all compile-time constants. Use `--mutate-operators=aor,ror` to instrument only specific categories, and `--mutate-scope=file.pony` to restrict instrumentation to specific source files.

The `pony-mutate` tool automates running all mutants against a test binary and reports which ones survived:

```sh
ponyc --mutate -b myapp .
pony-mutate ./myapp
```

Use `--format=json` to print a Stryker JSON report, or `--json-file=report.json` to write one alongside the terminal report. JSON reports include source contents, so the original source files must remain readable as UTF-8 text at their recorded paths. Reports are also written when no mutants are selected or covered.

In generic types and methods, the same mutation uses one ID across instantiations of the same implementing type definition. A default method has one set of mutant IDs, shared by every type that inherits it, because its code is written once, in its trait or interface. The `shared` field in `.mutants.json` is `true` for sites in generic code, even when only one instantiation is compiled, and for sites in a trait's or interface's default method body. Coverage is recorded separately for each replacement and only when an instantiation that supports it runs. For example, running a floating-point instantiation does not mark an integer-only complement replacement as covered, so `pony-mutate` reports no coverage for that replacement unless an integer instantiation runs.

## Fix SkipBits encoding the wrong number of padding bits for counts above 255

`SkipBits` in `binary_codec` truncated its bit count to a `U8` on encode. `SkipBits(264)` encoded 8 zero bits instead of 264, while decode read the full 264 bits. A message containing a `SkipBits` with a count above 255 could not be decoded back from its own encoding.

## cli bool options and args now accept only lowercase true and false

`OptionSpec.bool` and `ArgSpec.bool` accepted any letter case for `true` and `false` — `TRUE`, `True`, `tRuE`, `FALSE`, and so on all parsed successfully. The documented grammar allows only lowercase `true` and `false`. These inputs now produce a `SyntaxError`.

Programs that pass non-lowercase boolean values to bool options or arguments will see parse errors where they previously got a result.

Before:

```pony
// All of these parsed successfully
CommandParser(cs).parse(["app"; "--flag=TRUE"])   // true
CommandParser(cs).parse(["app"; "--flag=True"])   // true
CommandParser(cs).parse(["app"; "--flag=FALSE"])  // false
```

After:

```pony
// All of these are now SyntaxError
CommandParser(cs).parse(["app"; "--flag=TRUE"])
CommandParser(cs).parse(["app"; "--flag=True"])
CommandParser(cs).parse(["app"; "--flag=FALSE"])

// Lowercase still works
CommandParser(cs).parse(["app"; "--flag=true"])   // true
CommandParser(cs).parse(["app"; "--flag=false"])  // false
```

## Fix the argument buffer leak when ponyc exits during option parsing

`ponyc` no longer leaks memory when it exits after printing help or version information, printing the grammar, or rejecting an unrecognized option.

## Preserve inherited `iftype` specializations when composing traits

When one trait declared a method signature and another provided the same method with `iftype` specializations, listing the signature first could cause compilation to fail. The compiler now inherits the full method group in either order. A type can also override just the default or a matching specialization and inherit the other variants.

## Reduce PonyTest memory use for passing assertions

Unit and property tests that make many passing assertions in one behavior now use less memory when run without `--verbose`.

## Speed up sending objects between actors

When an actor sends a message, receives one, or collects its own garbage, the runtime looks up which actor owns each object it traces. Except on macOS, each thread now remembers the last region of memory it looked up, so lookups for objects in the same region skip most of that work. In most of our Linux benchmarks that pass arrays of objects back and forth between actors, programs ran 2–6% faster.

## Fix garbage collection when a tag aliases a val or iso reference

A Pony program could crash because the garbage collector freed data an actor could still reach. This could happen when the actor held a `tag` reference to an object and could also read that object's fields through another reference. The two references could be in the actor's own fields or in a message it sent or received, such as a message carrying both a `tag` and a `val` or `iso`. The runtime now keeps the data alive while the actor can still reach it.

## Preserve signaling NaNs in Pony float returns on 32-bit x86

On 32-bit x86, ordinary Pony methods preserve the bit pattern of signaling NaNs when returning an `F32` or `F64`. Calls through the C ABI, including bare methods and bare lambdas, can still set the quiet bit.

## Fix narrow integer C FFI calls on RISC-V

On RISC-V, C FFI calls now preserve narrow integer arguments and results according to the C calling convention. The previous behavior could corrupt values such as a TCP listener's port number, causing a client to connect to the wrong port.

## Allow garbage collection during a behavior

An actor can now reclaim memory during a long-running behavior. If the behavior repeatedly creates temporary objects, the actor can reuse some of their storage before the behavior returns. During a behavior, collection can happen only at the start of each iteration of a `while` or `repeat` loop, and when a recursive function starts or returns. After a call to `pony_triggergc`, the runtime can collect at the next such point that the behavior reaches before it returns. User finalizers still run between behaviors.

An actor can reclaim temporary objects while processing data it received or while another actor still holds an object it sent. The actor can lose its last readable reference to an object with a finalizer while the object's fields still need tracing. In that case, sharing even an unrelated object with another actor can delay collection until the behavior returns. If the runtime cannot trace all live references in a method or constructor, collection may also have to wait until that call returns. In some methods that call themselves or each other, collection waits until the recursion returns, so that deep recursion doesn't overflow the stack. Collection can also wait until the behavior returns while the actor's heap holds an object with a finalizer that the behavior reaches only through a `tag` or through one of its embedded fields, or doesn't reach at all. That happens only if the object has a field that isn't a primitive, such as a number or a `Bool`, or a tuple of primitives, and the last collection between behaviors also didn't reach the object through a readable reference to the object itself. An object that native code allocated, or whose constructor raised an error, can make collection wait this way until such a collection does reach it.

An actor that calls a foreign function that may retain a Pony pointer, including a function the compiler has not classified, collects only between behaviors for the rest of its lifetime. Using a raw pointer can have the same effect unless the compiler recognizes all its uses, such as checking it for null. Storing an object in a field of a `struct` has the same effect when the `struct` is in memory that Pony did not allocate, such as memory from a foreign function. So does storing a pointer there that is not written as `Pointer.create()` or `NullablePointer.none()`. A store into any other `struct` does not have this effect. A foreign function that keeps the address of a `struct` that Pony allocated does not keep the `struct`, or an object stored in it, alive: Pony code must hold a reference to the `struct`, as with a class. An actor can still collect after initializing a struct field directly with `Pointer.create()` or `NullablePointer.none()`. A callback from native code can also restrict an actor to collection between behaviors for its lifetime.

## Preserve `iftype` narrowing in inherited methods

Valid trait methods using `iftype` expressions or specialization guards could fail to compile after inheritance. The compiler now preserves narrowing when the receiving type passes one of its own type parameters to the trait, including when it passes the same parameter to several trait parameters.

## Fix `iftype` specialization selected for non-matching types when parameter names differ

An `iftype` specialization could run for a type that fails its guard when the specialization and the default method used different names for their type parameters.

```pony
primitive Example
  fun check[A: Any val](): I32 => 10
  fun check[B: Any val](): I32 iftype B <: U8 => 30
```

Calling `Example.check[U16]()` returned `30` instead of `10`. The guard `B <: U8` should fail for `U16`, selecting the default body.

## Fix inherited method using receiver's type argument for same-named method type parameter

When a type inherited a generic trait method and one of the type's own type parameters had the same name as a type parameter on the method, the compiler substituted the type's argument for the method's parameter. `Combined[None].check[Label](None, Label)` resolved `Label` to `None` because `Combined` and `check` both named a parameter `B`.

```pony
trait Group[A: Any val]
  fun check[B: Labeled](arg: A, item: B): U64 => item.label()

primitive Combined[B: Any val] is Group[B]
```

Calling `Combined[None].check[Label](None, Label)` failed to compile or produced wrong results because the compiler treated the method's `B` as the type's `B`.

Renaming one of the parameters is no longer required.

## Fix GC freeing the other fields of a struct whose first field is embedded

A Pony `struct` has no object header. When the first field of a struct is embedded, the struct and that field have the same address.

A program can hold a reference to that embedded field apart from the struct. Before this fix, the runtime could then trace that address as the type of the field and never trace it as the struct. The runtime did not trace the other fields of the struct. The runtime freed the memory of those fields and reused it while the struct still pointed at them. This happened during garbage collection of an actor's heap and during the trace of a message that an actor sends.

For example, struct `S` embeds a `C` in its first field `c` and has a second field `d`. An actor holds `_s.c` in its field `_c`, and the actor declares `_c` before its field `_s`. Before this fix, reads of `_s.d.n` could stop returning the value that `_s.d.n` was created with. Whether the reads returned a wrong value depended on when garbage collection ran, so the wrong values did not occur in every run of the program.

Now the other fields of the struct stay alive while the struct is reachable.

## Fix tracing that never finishes when a reference cycle runs through embedded objects

Embedded objects can form a reference cycle. Before this fix, the runtime's trace went around that cycle again and again and never finished. This happened during garbage collection and during the trace of a message that an actor sends. The simplest case is an embedded object that references itself.

Three forms of the cycle caused the hang:

- An embedded field inside a class object on the Pony heap, during garbage collection. This includes a cycle through two such objects.
- An embedded field of an actor, during garbage collection.
- An embedded `val` field of an actor, when the actor sends that field.

For example, class `A` embeds a `C` in its field `c`, and `C` has a field `self_ref`. The program sets `a.c.self_ref` to `a.c` and keeps only `a.c`. Before this fix, that program hung. Now the trace finishes.

## Fix an actor being collected while another actor holds its embedded field

An actor can send an embedded `val` field to another actor and then have no more work to do. Before this fix, the runtime could collect the sending actor while the other actor still held the field. The runtime could then reuse the memory of the sending actor for actors that the program created later.

Now the sending actor stays alive while another actor holds its embedded field.

## Fix GC freeing a struct's fields when a Pointer points at its start

To get this bug, your program must make a `Pointer` through FFI. If your program uses no FFI, this bug does not affect it.

A class can hold a `Pointer` to the start of a struct and also hold the struct itself, with the `Pointer` field first. Before this fix, the runtime could free the fields of the struct while they were still reachable. This happened in two cases:

- During garbage collection, the runtime freed a field of the struct while the class still held the struct.
- When an actor sent such a class to another actor, the runtime did not count the field of the struct for the receiving actor. The sending actor then freed the field while the receiving actor still held it.

Now the fields of the struct stay alive.

## Fix garbage collection of an embedded struct with no size

Before this fix, the garbage collector could free memory that a program still used when an embedded struct with no size shared its address with another object. A field with no size at the end of the object that holds it had the address one past the end of that object, which can be the address of the next object on the heap. A field with no size at the same offset as another embedded object had that object's address. The garbage collector could then free the fields of the other object, or free the object that holds the field while the program still held the field.

Now the garbage collector keeps the object that holds such a field alive while the program holds the field, and it keeps the fields of the other object alive. The field still has the address C gives it: the address of the object that holds it plus the field's offset. C code reads and writes a flexible array member or a zero-length array at that address, such as the `pos` member of alsa-lib's `snd_pcm_chmap_t`.

A class, struct, or actor that ends in such a field, directly or as the last field of an embedded class or struct at its end, now takes one more byte of memory. That byte can move it to the next heap size class. The byte is not room for the field's data: C code must still allocate the room for the data after the struct. The layout of the fields doesn't change, and neither does the size where another type embeds it.

## Speed up GC for string and array literals

The compiler creates string literals, constant array literals, and primitive instances as constants. A program can never free these objects. The garbage collector now skips these objects and no longer traces them.

In one of our benchmarks, an actor holds many references to string literals and collects its garbage at the end of every behavior. With release builds and one scheduler thread, that actor now does about 4.7 times as many collections per second: 904.0 instead of 193.5. A second version of the benchmark went from 197.2 to 840.4 collections per second, about 4.3 times as many. Our other benchmarks changed by about 1–2%.

## Fix JSONPath stack overflow on deeply nested `@`-relative filter chains

A JSONPath query with deeply nested `@`-relative filters (`$[?@[?@[?...`) overflowed the native stack during evaluation. Each level of `@`-relative filter nesting re-enters the evaluator through native calls, so a document with matching structure at every level consumed one native stack frame per level.

The evaluator now counts re-entry depth and returns an empty result when it exceeds 1024, the same limit the parser enforces on expression nesting.

## Fix non-empty array literals in embedded fields

The compiler now accepts declarations such as `embed values: Array[U32] = [7]`. A loop can also initialize an embedded array with a constructor call or array literal supplied by `break`. If the loop returns an existing array, the compiler now reports an error.

## Fix result typing for `break` from a nested loop's `else`

A `break` with a value in an inner loop's `else` exits the enclosing loop. The compiler previously included the value's type in the inner loop's result type. It now includes it in the enclosing loop's result type.

## Add viewpoint adaptation hint to assignment errors

When accessing a field or calling a method through a non-`ref` receiver, viewpoint adaptation changes the result's capability. Previously, the error message showed only the adapted capability and pointed at the original type annotation, with no explanation of why the two differed.

```
let a: Array[String ref] val = ...
let s: String ref = a(0)?
```

```
String val is not a subtype of String ref^: val is not a subcap of ref^
```

The annotation says `ref`; the error says `val`. The `val` capability of `a` adapted `ref` to `val`, but nothing in the message showed that chain.

The compiler now adds an informational line identifying the receiver and its capability:

```
a val reference to this Array[String val] viewpoint-adapts field and method types
```

## Fix type parameter bugs in generic methods

When a class, actor, primitive, or object literal inherited a generic default method from a trait or interface, and the method had a type parameter with the same name as one of the inheriting type's type parameters, the compiler could treat the two as the same type parameter. Programs that should compile were rejected with `type does not implement its provides list`, explained by lines such as `Into #any ^ is not a subtype of Into #any ^` or `Any val^ is not a subtype of R val ^`. The workaround was to rename one of the type parameters.

```pony
trait Events[T: Any val]
  fun ref get_event(): T

  fun ref map[R: Any val](f: {(T): R} val): Events[R] =>
    Mapped[T, R](this, f)

// Mapped's R and map's R are different type parameters.
class Mapped[T: Any val, R: Any val] is Events[R]
  let _from: Events[T]
  let _f: {(T): R} val

  new create(from: Events[T], f: {(T): R} val) =>
    _from = from
    _f = f

  fun ref get_event(): R =>
    _f(_from.get_event())
```

This program used to fail to compile. It now compiles.

The same kind of name clash caused other failures, which are also fixed:

- When the inherited method used its type parameter inside a lambda or object literal, the program was rejected with `can't reuse name`.
- A default method whose body or default arguments contained a generic lambda, or an object literal with a generic method, behaviour or constructor, was rejected with `can't reuse name` when that lambda's or method's type parameter had the same name as one of the inheriting type's.
- A generic default method from a trait in another package was rejected when its type parameter had the same name as a type in the inheriting type's package, with `type parameter shadows existing type` or `can't reuse name`.
- The compiler could crash with an assertion failure in `is_nominal_sub_structural` when the type parameter was passed on through an intermediate trait.
- The compiler could hang on an object literal inside a generic method when the object literal provided a trait whose generic method had a type parameter with the same name as the enclosing method's.

Other problems with generic methods are also fixed:

- An `iftype` condition or specialization guard in a trait's generic default method that mentions the method's own type parameter, such as `iftype B <: Comparable[B] val`, was rejected with `type argument is outside its constraint` in every type that inherited the method.
- A type whose generic method has a specialization could be rejected as a subtype of an interface with the same method group. This happened when the type inherited the method group from a trait or interface, or when the guard tested a union (`iftype A <: (U32 val | U16 val)`), an interface such as `Stringable val`, a type that names another of the method's type parameters (`iftype A <: ReadSeq[B] val`), or a type that names the interface's own type parameter (`iftype A <: Array[X] val`).
- Two specializations in one method group that guard different type parameters under the same name, such as `f[A, B] iftype B <: U32 val` and `f[B, A] iftype B <: U32 val`, were reported as unreachable. A specialization made unreachable by an earlier one whose type parameter has a different name was not reported, and in some programs crashed the compiler; it is now reported as unreachable.
- A type could be rejected as a subtype of an interface when its specialization guard had the same `and` or `or` clauses as the interface's in a different order, such as `iftype B <: U8 val and A <: U32 val` against `iftype A <: U32 val and B <: U8 val`.
- A type could be accepted as a subtype of a trait or interface when its specialization's guard tested the same type as the trait's or interface's, such as `U32 val`, but on a different type parameter. A call through the trait or interface could then run the type's default method where the trait's or interface's specialization applied, or the type's specialization where it didn't. Guards on a method's type parameters are now matched by position, so such a type is rejected. For example, with this interface:

  ```pony
  interface I
    fun f[A: Any val, B: Any val](a: A, b: B): U8
    fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U32 val
  ```

  this class is no longer an `I`, because its guard tests its second type parameter:

  ```pony
  class C
    fun f[B: Any val, A: Any val](a: B, b: A): U8 => 0
    fun f[B: Any val, A: Any val](a: B, b: A): U8 iftype A <: U32 val => 1
  ```

  Guard the same type parameter as the interface, here `iftype B <: U32 val`. The same applies when a specialization guards one of the type's own type parameters where the trait or interface guards one of the method's: such a type is now rejected too.

## Reduce memory use, build time, and binary size of optimized builds

ponyc now keeps one copy of functions whose compiled code is identical, such as the same method of a generic class used with different type arguments. In optimized builds ponyc hands the linker less code, so linking uses less memory, builds finish sooner, and binaries are smaller. Building the standard library's test program on Linux x86-64, peak memory dropped from about 11.7 GB to 8.9 GB, build time from about 246 seconds to 153, and the binary from 129 MB to 77 MB.

In a debugger or profiler, one of these functions can appear under the name of another function with the same code. Debug builds (`-d`) are unchanged.

## Use less memory while linking

ponyc now releases the memory it used for code generation before the linker starts, so ponyc and the linker no longer hold that memory at the same time. Building the standard library's test program with optimizations, the peak memory of ponyc and the linker together dropped from about 8.9 GB to 7.3 GB on glibc-based Linux x86-64 and from about 7.3 GB to 6.7 GB on Windows x86-64. On macOS the peak didn't change. Builds on Linux distributions that use musl, such as Alpine, weren't measured.

## Fix ponyc requiring the macOS version it was built on

On macOS, the `ponyc` binary was built for the macOS version of the machine that built it, instead of macOS 13 like the rest of Pony's macOS binaries. Recent releases, including 0.78.2, require macOS 26 on Apple silicon and macOS 15 on Intel. `ponyc` is now built for macOS 13.

## Release ponyc's memory before linking

On Linux, macOS, and the BSDs, ponyc's memory is now freed before the final link starts, so peak memory use during a build is lower. On the optimized stdlib test build on macOS arm64, combined peak memory dropped from 17.8 GB to about 11 GB. On Linux x86-64, it dropped from about 9.0 GB to 6.4 GB. Memory use on Windows is unchanged.

To do this, `ponyc` is now a small program that runs the compiler, a new binary named `ponyc-compiler`, and then runs the linker, `ponylink`, after the compiler has exited. If you package ponyc, `ponyc`, `ponyc-compiler`, and `ponylink` must be installed together. Installing with `cmake --install` or ponyup already does this.

To run the compiler under a debugger, valgrind, or a profiler, run `ponyc-compiler` instead of `ponyc`. It is in the same directory as `ponyc`: `<prefix>/lib/pony/<version>/bin/`. Running `ponyc` under one of those tools shows only the small program that starts the compiler.

Some output now comes in a different order for the final link, which is the only link in a single-package build. `--stats` output prints before the linker's output, a plugin's final hook runs before the link, and the file written by `--pass-timings-json` doesn't include the link's status or time.

If `ponyc` is killed with SIGKILL, the compiler is killed with it on Linux and FreeBSD. On macOS, OpenBSD, and DragonFly, the compiler runs to the end, then removes the link's temporary files and exits without linking.

## Fix names in inherited default methods resolving in the inheriting type's scope

When a type inherited a default method from a trait, names in the method's body could resolve to declarations visible from the inheriting type instead of the ones visible where the method is written. In this program, `Bar`'s type parameter `Helper` took the place of `lib`'s primitive `Helper` in `make()` as `Bar` inherits it:

```pony
// main.pony
use l = "lib"

actor Main
  new create(env: Env) =>
    env.out.print(Bar[Wrap].make())

primitive Wrap
  fun name(): String => "WRAP (captured!)"

class Bar[Helper: Wrap] is l.Foo
```

```pony
// lib/lib.pony
trait Foo
  fun make(): String => Helper.name()

primitive Helper
  fun name(): String => "helper"
```

The program printed `WRAP (captured!)`. It now prints `helper`. Names in an inherited default method now resolve where the method is written. This fixes issues #6710, #6711, #6725, and #6729.

## Fix several compiler crashes and false errors

These programs crashed the compiler, were rejected with errors they should not have had, or crashed at run time:

- A class that defined its own body for a method that two of its traits gave default bodies, each declaring a local, was rejected with an unrelated error: `Local variable s is not assigned a value in all code paths`. It now compiles and uses the class's body. This fixes issue #6722.
- Overriding one of a trait's guarded specializations, which this release adds (see "Preserve inherited `iftype` specializations when composing traits"), also works when the override writes the guard differently from the trait, for example as a union with its members in the other order, or through a type alias. The override is used both on the class and through the trait. This fixes issue #6728.
- The compiler failed an assertion when an object literal provided an intersection of traits or interfaces declared after the literal, including through an alias of the intersection. This now compiles. This fixes issue #6731.
- Two traits that declared the same generic method with different type parameter names got a `clashing definitions` error. The type parameters now match by position. This fixes issue #6733.
- The compiler segfaulted when an object literal inherited a trait method that calls a method on a value narrowed by `iftype`. This now compiles. This fixes issue #6735.
- A generic trait method got the wrong type argument when an object literal inside the method provided the same trait. The program compiled, then segfaulted when it called the method on an object made from the literal. The call now uses the type argument given in that call. This fixes issue #6736.

## Fix object literals and lambdas in trait default methods

Object literals and lambdas written in a trait's default methods crashed the compiler or failed to compile in these cases:

- The literal's type grows with each use, such as a literal of `T[Array[A] val]` inside `T[A]`. One such program failed with `can't find definition of 'A'`.
- The literal captures `this`.
- The literal provides the trait it is written in.
- Two traits build each other's literals.
- The literal has an `iftype` on one of the trait's type parameters, and the type that provides the trait passes a concrete type or a type parameter with another name for it, such as `class C is T[U8]` or `class C[B] is T[B]`. Such a program failed with `can't find definition of 'A'`.

These now compile. A program that keeps calling methods whose types grow without limit still gets the compiler's maximum type instantiation depth error.

## Fix generic code instantiated with unions

A program that called a generic method returning `(A | B)` with `U8` for both `A` and `B` did not finish compiling: the compiler was still running when it was stopped after 10 minutes. The union of a type with itself is now that type, and the program compiles.

A method of `Foo[A]` that returns a `Foo[(A | None)]`, called again on its result, failed with `reached the maximum type instantiation depth`. `Foo[((A | None) | None)]` is now the same type as `Foo[(A | None)]`, so the program compiles.

## Fix debug info for inherited methods

Debug info for a method a type inherits from a trait named the inheriting type's file. It now names the file and line of the trait method whose body it has. This affects what a debugger shows when it steps into an inherited method.

## Fix errors in a trait's code being reported again for each inheriting type

An error in a trait's code is now reported once, where it is written. Before, it was reported once for the trait and again for each type that inherited the code. This fixes issue #6724.

For example, a trait method with a `try` that can never error, inherited by two classes, produced 3 `try expression never results in an error` errors. It now produces 1. A bad default argument in a trait method, inherited by two classes and called through both, produced 5 errors. It now produces 1:

```
Error:
main.pony:2:17: default argument is not a subtype of the parameter type
  fun f(x: U8 = "s"): U8 => x
                ^
```

Some errors in a trait's code happen only for one inheriting type. Such an error now carries a note naming the method, the type, and the trait. Here `me()` returns `this`. That's fine in `C`, but a struct can't inherit a method that uses `this` as a value:

```pony
trait Named
  fun me(): Any tag => this

class C is Named

struct S is Named

actor Main
  new create(env: Env) =>
    C
    S
```

The error now has a note that names `S`:

```
Error:
main.pony:2:24: a struct can't inherit a method that uses 'this' as a value
  fun me(): Any tag => this
                       ^
    Info:
    main.pony:6:13: in method 'me' inherited by S from Named
    struct S is Named
                ^
    main.pony:6:8: giving S its own 'me' resolves this
    struct S is Named
           ^
```

## Fix compiler crash on a default argument that uses itself

A default argument that needs itself through other default arguments crashed the compiler:

```pony
primitive P
  fun f(x: U8 = P.g()): U8 => x
  fun g(y: U8 = P.f()): U8 => y

actor Main
  new create(env: Env) => env.out.print(P.f(3).string())
```

It now reports `default argument of parameter 'x' of 'P.f' uses itself through default arguments`.

## Fix compiler crash on a call through a type parameter whose constraint has a wider result type

The compiler failed an assertion while generating code for this program. `G[A]` calls `get()` through its type parameter, whose constraint declares `get(): (U64 | None)`, and the type argument `Hi`'s `get()` returns the narrower `U64`:

```pony
interface HasGet
  fun get(): (U64 | None)

class Hi
  new create() => None
  fun get(): U64 => 7

class G[A: HasGet box]
  fun f(x: A): String =>
    let v: (U64 | None) = x.get()
    v.string()

  fun g(x: A): String =>
    match x.get()
    | let n: U64 => "u64 " + n.string()
    | None => "none"
    end

actor Main
  new create(env: Env) =>
    env.out.print(G[Hi].f(Hi))
    env.out.print(G[Hi].g(Hi))
```

It now compiles and prints `7` and `u64 7`.

## Fix `_final` rejected for calling a generic method whose sending branch can't run

A `_final` that called a generic method with a fixed type argument was rejected with `_final cannot create actors or send messages` when the method had a branch that might send a message, even if that branch can't run for that type argument. Here `g()`'s `iftype` branch can't run for `G[U8]`:

```pony
interface Pinger
  fun ping()

class Quiet is Pinger
  fun ping() => None

class G[A: Any val]
  new create() => None
  fun g(p: Pinger box) =>
    iftype A <: String then p.ping() end

actor C
  let _p: Quiet = Quiet
  new create() => None
  fun _final() => G[U8].g(_p)

actor Main
  new create(env: Env) =>
    C
    env.out.print("ok")
```

This now compiles and prints `ok`.

## Calls on `this` in a trait's default methods use the trait's declared types

Inside a trait's default method, a call on `this` now has the result type the trait declares, in every type that inherits the method. Before, in a class that overrode the called method with a narrower result type, the call had the class's narrower type. This changes which branch an `iftype` takes and which type argument a generic method gets.

```pony
primitive Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end

trait T
  fun get(): (U64 | None) => None
  fun label(): String => Name(get())

class C is T
  new create() => None
  fun get(): U64 => 1

actor Main
  new create(env: Env) =>
    env.out.print(C.label())
```

This printed `u64`. It now prints `other`, because `get()` in `label()` has the type `(U64 | None)`. To work with the narrower type, match on the value:

```pony
trait T
  fun get(): (U64 | None) => None
  fun label(): String =>
    match get()
    | let n: U64 => Name(n)
    | None => Name(None)
    end
```

This prints `u64`.

Some trait code that 0.78.2 rejected now compiles. This program was rejected with `right side must be a subtype of left side`, because `v` got `C`'s type `U8`. It now prints `ok`:

```pony
trait Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    var v = mk()
    v = None
    "ok"

class C is Foo
  new create() => None
  fun mk(): U8 => 3

actor Main
  new create(env: Env) =>
    env.out.print(C.f())
```

## Reject a trait's default `_final` that calls a sending method through a local, `if`, or tuple holding `this`

A trait's default `_final` can be rejected where 0.78.2 accepted it. A `let` or `var` bound to `this`, an `if` whose branches are `this`, and a tuple that holds `this` have the trait's type, so a call through them is checked as a call on the trait. This program compiled on 0.78.2 and is now rejected with `_final cannot create actors or send messages`. Write the `_final` in the type that needs it instead. A direct call on `this` in the trait's `_final` is an error too.

Before:

```pony
actor Pinger
  be ping() => None

trait Foo
  fun tag g() => Pinger
  fun _final() =>
    var me = this
    me.g()

class C is Foo
  new create() => None
  fun tag g() => None

actor Main
  new create(env: Env) =>
    C
    env.out.print("ok")
```

After:

```pony
trait Foo
  fun tag g() => Pinger

class C is Foo
  new create() => None
  fun tag g() => None
  fun _final() => g()
```

## A struct can no longer take a trait's default method that binds `this` to a local or partially applies a method on it

A trait's default method is now checked once, in the trait, where `this` has the trait's type. A local bound to `this`, `let` or `var`, holds `this` as a value of the trait's type, and so does the object a partial application on `this` makes, such as `this~g()`. A struct is not a subtype of the traits it provides, so a struct that provides the trait can no longer take such a method. This program compiled on 0.78.2 and printed `n`:

```pony
trait T
  fun n(): String => "n"
  fun f(): String =>
    let x = this
    x.n()

struct S is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(S.f())
```

It is now rejected with `a struct can't inherit a method that uses 'this' as a value` at `this` in `f()`. Call the method on `this` directly instead:

```pony
trait T
  fun n(): String => "n"
  fun f(): String => this.n()
```

This program, with a partial application, compiled on 0.78.2 and printed `7`:

```pony
trait T
  fun g(): U8 => 7
  fun ref f(): U8 =>
    let l = this~g()
    l()

struct S is T
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(S.f().string())
```

It is now rejected with `a struct can't inherit a method that uses 'this' as a value` at `this` in `f()`. Give the struct its own method, which compiles and prints `7`:

```pony
struct S is T
  new create() => None
  fun ref f(): U8 =>
    let l = this~g()
    l()
```

A default method that uses `this` only to call methods on it, directly or through a chain such as `this.>g().h()`, or that compares it with `is`, `isnt`, or `digestof`, still works in a struct. The other uses of `this` as a value, such as returning it, storing it in a field, or passing it as an argument, were already errors in a struct on 0.78.2. They are now reported at `this` in the trait's method, with the message `a struct can't inherit a method that uses 'this' as a value` and a note naming the struct, once for each struct that takes the method.

## Reject inheriting a default method from a trait provided with two sets of type arguments

A class, actor, struct, primitive or object literal that provides one trait twice with different type arguments, and takes a default method from that trait without defining the method itself, is now rejected. On 0.78.2 it compiled, and when the method's body used the type arguments, which ones it used depended on the order of the provides list:

```pony
primitive Name
  fun apply[X](): String =>
    iftype X <: U8 then "u8" else "other" end

trait T[A: Any val]
  fun label(): String => Name[A]()

trait S1 is T[U8]
trait S2 is T[String]

class C1 is (S1 & S2)
  new create() => None

class C2 is (S2 & S1)
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C1.label() + C2.label())
```

This printed `u8other`. It is now rejected with `C1 can't take T's method 'label' under two sets of type arguments, T[U8 val] and T[String val]`, with notes `T[U8 val] comes from here` and `T[String val] comes from here` at the two provides entries, and `the method is here; giving C1 its own 'label' resolves this`. `C2` gets the same error.

The error is reported whether or not the method's body uses the type arguments, so a method such as `fun name(): String => "n"` in `T` is also rejected. Give the type its own method:

```pony
class C1 is (S1 & S2)
  new create() => None
  fun label(): String => Name[U8]()

class C2 is (S2 & S1)
  new create() => None
  fun label(): String => Name[String]()
```

A trait or interface can provide `T` twice without defining the method. A class, actor, struct, primitive or object literal that gets the method from it has to define the method:

```pony
trait S is (T[U8] & T[String])

class C is S
  new create() => None
```

This is rejected with `C can't take T's method 'label', because S provides it under two sets of type arguments, T[U8 val] and T[String val]`. If `S` is generic, `C` is rejected even if the type arguments it gives `S` make the two sets the same.

## `use` aliases in a trait's file no longer leak into inheriting types' files

A `use` alias in a trait's file was visible in the file of a class that inherited from the trait. It no longer is. Code that relied on the leaked alias now fails with `can't find declaration of`. Add the `use` to the file that names the alias.

Before:

```pony
// lib/lib.pony
use u = "../ua"

trait Foo
  fun make(): String => u.Thing.name()
```

```pony
// main.pony
use l = "lib"

actor Main
  new create(env: Env) =>
    env.out.print(Bar.make())
    env.out.print(u.Thing.name())

class Bar is l.Foo
```

After:

```pony
// main.pony
use l = "lib"
use u = "ua"

actor Main
  new create(env: Env) =>
    env.out.print(Bar.make())
    env.out.print(u.Thing.name())

class Bar is l.Foo
```

## Object literals and lambdas in trait methods that capture nothing are one type

An object literal or lambda written in a trait method that captures nothing is now one type wherever the method is inherited. This changes the results of `is` and `digestof` for these objects.

```pony
trait T
  fun n(): String => "n"
  fun m(): T val => object val is T end

class C1 is T
  new create() => None

class C2 is T
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print((C1.m() is C2.m()).string() + " "
      + (C1.m() is C1.m()).string() + " "
      + (C1.m().m() is C2.m().m()).string() + " "
      + (C1.m() is C1.m().m()).string())
```

This printed `false true true false`. It now prints `true true true true`.

The same holds for a lambda whose type comes from the method it is passed to:

```pony
trait T
  fun app(f: {(U64): U64} val): {(U64): U64} val => f
  fun g(): {(U64): U64} val => app({(x) => x + 1})

class val C is T
  new val create() => None

class val D is T
  new val create() => None

actor Main
  new create(env: Env) =>
    env.out.print((C.g() is D.g()).string() + " " + (C.g() is C.g()).string())
```

This printed `false true`. It now prints `true true`.

In a generic trait, the literal is one type for each type argument. Two classes that both provide `T[U8]` share it.

## Compiler-generated names of anonymous classes can be numbered differently

The names the compiler generates for anonymous classes, such as `$1$4`, can be numbered differently. In this program, `__loc.type_name()` in the object literal in `Main` printed `$1$4`. It now prints `$1$2`:

```pony
// main.pony
class C is T
actor Main
  new create(env: Env) =>
    C.mk()
    let o = object val fun n(): String => __loc.type_name() end
    env.out.print(o.n())
```

```pony
// t.pony
trait T
  fun mk(): Any val =>
    let v: U8 = 1
    object val fun k(): U8 => v end
```

The compiler generates these names and they are not stable, so don't depend on their numbers.

## `__loc` default arguments filled in by calls in a trait's default method name the trait

A `__loc` default argument filled in by a call in a trait's default method now names the trait as the type, not the inheriting type:

```pony
primitive Where
  fun apply(l: SourceLoc = __loc): String =>
    l.type_name() + "." + l.method_name()

trait T
  fun here(): String => Where()

class C is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.here())
```

This printed `C.here`. It now prints `T.here`.

## Tools show each trait default method once

Tools built on the `pony_compiler` library now visit each default method body once, where it is written in the trait. `AST.visit` and the position index skip the nodes for which `AST.is_inherited_code()` returns `true`.

As a result:

- pony-lint reports advice in a trait's default method, such as `exhaustive-match`, once instead of once per inheriting type.
- pony-lsp hover inside a trait's default method shows the trait's types.
- pony-agent-server's implementors list shows the class made from a literal in a trait method once.

A type's method that comes from a trait's default method has no body when the program is compiled with a limit of `PassExpr`. It gets the trait's body when compiling goes on to `PassFlow` or later. Two errors are found only when a type gets the trait's body, so a session that stops at `PassExpr`, as pony-lint does, doesn't report them: a class, actor, struct, primitive or object literal taking a trait's default method under two sets of type arguments, and a struct taking a default method that uses `this` as a value.

## Numeric literals typed by a trait's type parameter are no longer range-checked for each type argument

A numeric literal in a trait's default method whose type is the trait's type parameter is no longer checked against each type argument. This program was rejected with `Literal value is out of range for type (U8)`:

```pony
trait T[A: (Real[A] val & Number)]
  fun f(): A => 300

class C is T[U8]
  new create() => None

class D is T[U64]
  new create() => None

primitive G
  fun g[A: (Real[A] val & Number)](): A => 300

actor Main
  new create(env: Env) =>
    env.out.print(C.f().string() + " " + D.f().string() + " " + G.g[U8]().string())
```

It now compiles and prints `44 300 44`. In `C`, 300 wraps to 44 as a `U8`, the same as the generic function `G.g[U8]()` already did on 0.78.2.

## Allow using a private type from another package through a public alias

A private type can now be used from another package when a public type alias in the type's own package names it. You can call its public constructors and methods and read and assign its public fields. A package that wants to be the only one to create values of the type gives its constructors private names. Before, this was rejected with `can't lookup fields or methods on private types from other modules`.

```pony
// lib/lib.pony
primitive _H
  fun name(): String => "h"
type PubH is _H
primitive MakeH
  fun apply(): PubH => _H
```

```pony
// main.pony
use l = "lib"

actor Main
  new create(env: Env) =>
    env.out.print(l.MakeH().name())
```

This now prints `h`. The type's private methods and fields stay private. An alias that names the private type only as a type argument does not count, and without such an alias the lookup is still rejected.

## Add an `AST` method to identify inherited code

`AST` in the `pony_compiler` library has a new `fun box` method, `is_inherited_code(): Bool`. It returns `true` for a method a type inherited from a trait or interface, whose body is written in the trait or interface. `AST.visit` skips these nodes and everything below them, and visits their text in the trait or interface where it is written. A class the compiler makes from an object literal in a trait method is not inherited code: it is one class, and `AST.visit` visits it where the literal is written.

A walk that goes through `children()` itself can use `is_inherited_code()` to skip the same nodes `AST.visit` skips:

```pony
use "pony_compiler"

primitive CountMethods
  fun apply(ast: AST box): USize =>
    var n: USize = if ast.id() == TokenIds.tk_fun() then 1 else 0 end
    for child in ast.children() do
      if not child.is_inherited_code() then
        n = n + apply(child)
      end
    end
    n
```
## Fix cycle detector crash when actors form overlapping reference cycles

A Pony program could crash with an assertion failure in the garbage collector's cycle detector when several actors that referenced each other became unreachable at the same time. The crash depended on the allocator's memory layout, so it appeared on some platforms and not others.

## Fix a debug ponyc crash when printing a string in the AST

A debug build of ponyc could abort with `pool_arena check failed: rec->size_class == index` while it printed the AST with `--ast` or `--astmodule`, or while it printed a tree problem found by `--checktree`. The abort happened when the AST held a string whose escaped length was a power of two from 32 bytes through 1 MiB. The escaped length counts each double quote, backslash and NUL byte as two bytes. A docstring in `builtin` has such a length, so `ponyc --ast` aborted for every program. Release builds configured with `-DPONY_ALWAYS_ASSERT=ON` had the same problem. ponyc now prints these strings without the abort.

## Fix compiler crash on an operator in `runtime_override_defaults`

The compiler crashed with a segmentation fault when the `runtime_override_defaults` method of the `Main` actor used an operator on a number, such as `==`, `<`, or `+`. A call to a recursive primitive function, or to a method such as `min` that uses an operator, crashed it the same way. For example, the compiler crashed on this program:

```pony
actor Main
  new create(env: Env) => None

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponynoyield = U32(1) == 1
```

The program now compiles.

## Fix compiler crash when `runtime_override_defaults` calls a primitive function that uses private code

The `runtime_override_defaults` method of the `Main` actor can call functions on primitives. The compiler crashed with a segmentation fault when such a function, in another package, used a private type, a private method, or a private constructor from its own package. For example, `F64.sqrt` calls a private constructor in the builtin package, so the compiler crashed on this program:

```pony
actor Main
  new create(env: Env) => None

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    F64(4).sqrt()
```

The program now compiles. Some builtin number methods, such as `divc` and `string()`, crashed the compiler the same way. They no longer crash it, but the compiler still rejects them with "the runtime_override_defaults method of the Main actor can only call functions on primitives". `divc` calls builtin code that uses methods on a type parameter, and `string()` creates a `String`, which is a class.

## Fix `runtime_override_defaults` accepting calls to non-primitives through method chains

The `runtime_override_defaults` method of the `Main` actor may only call functions on primitives. The compiler didn't apply that rule to method chains (`x.>f()`). It accepted a chained call on a variable or parameter whose type is a class or an actor. It also didn't check the body of a primitive function called through a chain. Both gaps applied in `runtime_override_defaults` and in every primitive function it calls, directly or through other calls. A program that created an actor inside a primitive function called through a chain compiled and then segfaulted when it started. For example, the compiler accepted this program even though `P.f` calls a method on a class:

```pony
class Foo
  new create() => None
  fun get(): U32 => 4

primitive P
  fun f(): U32 => Foo.get()

actor Main
  new create(env: Env) => None
  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    P.>f()
```

The compiler now rejects it with "the runtime_override_defaults method of the Main actor can only call functions on primitives". A chained call is now checked the same way as the same call written with `.` instead of `.>`. Method chains on primitives still compile.

## Fix `can't reuse name` for a trait method's parameter or local named like a provider's method

A parameter or local in a trait's or interface's method could not have the same name as a method of a type that provides the trait or interface. The trait compiled, but the compiler rejected each type that provided the trait and had a method of that name. The `can't reuse name` error pointed at the parameter or local in the trait. The name is now allowed, and the trait's method uses its own parameter or local:

```pony
trait T
  fun f(): U8 =>
    let y: U8 = 1
    y

class C is T
  fun y(): U8 => 2
```

`C.f()` returns `1`. A parameter or local in a method that a type declares itself is still an error when it has the same name as a method the type gets from a trait.

## Move a boxed number to the stack when a match tests it

On 64-bit targets, ponyc puts a number wider than 32 bits, such as a `U64`, in a heap-allocated box when it stores the number in a union-typed value. In optimized builds, ponyc moves a box to the stack when no other code keeps a reference to the box. A `match` on the union stopped that move, so the box stayed on the heap. In a tight loop, the allocations took most of the run time. ponyc now moves these boxes to the stack. A loop that matches a `(U64 | None)` no longer allocates on each pass.

## Fix compiler crash on a method chain on a literal number

The compiler crashed with an assertion failure, instead of reporting an error in your code, when a method chain (`.>`) called a method such as `add` or `neg` on a literal number:

```pony
actor Main
  new create(env: Env) =>
    let x: U8 = 1.>add(1)
```

The compiler now reports "can't do method chaining on a literal number" at the chain, the same way it reports "can't do partial application on a literal number" for `1~add(1)`. A chain on a typed number, such as `U8(1).>add(1)`, still compiles.

## Fix `FilePath.mkdtemp` hanging when it can't create the directory

`FilePath.mkdtemp` never returned when it couldn't create the temporary directory for a reason other than a name collision. For example, when the parent directory wasn't writable or the prefix was too long, `mkdtemp` retried with new names forever and kept one CPU core busy.

`mkdtemp` now retries with a new name only when the name already exists. For any other failure, it raises an error.

## Fix a compiler optimization bug that could make a loop read the wrong object

In an optimized build, a loop that keeps an earlier iteration's object in a field could read the wrong object. The bug is now fixed.

## Fix debug info for a default argument declared in another file

The debug info for a default argument gave the caller's file with the default argument's line number. When the default was declared in a different file from the call, debuggers showed a line that doesn't exist or an unrelated line, and you couldn't set a breakpoint on the default where it's written. Debuggers now show the file and line where the default argument is written, and a breakpoint there stops in the default argument's code.

## Fix a default argument overwriting a caller's local of the same name

When a default argument declared a local with the same name as a local in the calling method, the default argument's code wrote to the calling method's local. That local held the wrong value after the call, or the program could crash when the two locals had different types. The default argument's local is now separate from the calling method's local. The same fix covers a `then` clause on a `try` that declared a local with the same name as one in the `try` body or `else` clause, which could crash the program.

## Fix ponyc writing through a link at some of its output file names

ponyc writes some files under names that anyone can predict: the LLVM bitcode and LLVM IR files in the output directory, the C headers for `\c_api\` types, the temporary file beside the `--pass-timings-json` path, and, on 32-bit targets, the linker arguments file. ponyc opened each of these names and truncated what was there. If another local user who can write to that directory had put a symlink or a hard link at one of those names, ponyc overwrote the file that the link points to, with your permissions.

Now ponyc removes whatever is at the name and creates a new file. It never writes through a link. If ponyc can't remove what is at the name, the build fails and the error says why. If you put a symlink at one of these names on purpose, so that ponyc writes the file somewhere else, ponyc now replaces the symlink with a regular file.

## Fix compiler crash when a function returns a parameter whose type can't be consumed

The compiler crashed with an assertion failure, instead of reporting an error, when a function returned one of its parameters and that parameter's type can't be consumed. An ephemeral `iso^` type is one such type:

```pony
primitive P
  fun h(x: String iso^): String iso^ => x
```

The compiler now reports "illegal type for parameter" for this parameter.

The same crash happened in two other cases, and both now get an error too: returning a match capture of such a type with `return`, and returning a parameter whose type an `iftype` narrows to such a type.

## Fix a generic method's own type parameter used as its class's type argument

Inside a generic method of a generic class, a call through the class with the method's own type parameter as the type argument used the wrong parameter types. For example, inside `C`'s `fun f[A]`, the compiler gave the `x` parameter of `C[A].f[U8](...)` the type `U8`, the call's type argument, instead of `A`. The compiler accepted this program, and the program crashed at run time:

```pony
class C[X: Stringable val]
  fun f[A: Stringable val](a: A, x: X, depth: U8): String =>
    if depth > 0 then
      C[A].f[U8](1, 2, depth - 1)
    else
      x.string()
    end

actor Main
  new create(env: Env) =>
    env.out.print(C[String].f[String]("a", "ok", 1))
```

Subtype checks of `C[A]` inside that method went wrong the same way, and so did generic constructors called through `C[A]`. The compiler rejected correct code with this shape, such as passing `a` as `x` in the inner call (`argument not assignable to parameter`), or `let i: I[A] = C[A]` for an interface `I[X]` that has the same `f` as `C[X]` (`right side must be a subtype of left side`). It also accepted some subtype checks that are wrong. The compiler now gives `x` the type `A` in these cases, accepts the correct code, and rejects the program above.

## Fix ponyc not reporting a failed write of a C export header

ponyc writes C headers for `\c_api\` types. If writing one failed, for example because the disk was full, ponyc didn't notice. The build carried on with a partial header, and any error came later with a message that didn't point at the header. Now the build stops with an error that names the header and, when the system reports one, the reason. ponyc also removes the partial header.

## Fix ponyc deleting files outside the output directory on macOS

On macOS, when you build without `--strip`, ponyc removes the `<program>.dSYM` and `<program>.lto_objects` directories next to the program that it builds. If one of those names was a symlink to a directory, ponyc deleted the contents of the directory that the symlink points to. Another local user who can write to your output directory could put such a symlink there and make your build delete your files. If that user created one of those directories before your build, they could also put a symlink in place of a directory inside it while ponyc removed it, with the same result.

Now ponyc removes such a symlink as a link and leaves the directory that it points to alone. If a symlink appears while ponyc removes the directory, ponyc doesn't follow it.

## Fix type argument inference errors that described the wrong cause

When the compiler couldn't infer a type argument, its error could describe the wrong cause. If an argument was given but its type couldn't determine the type parameter, as with a lambda, or a class that has an interface's methods without providing the interface, the error said that no argument was given:

```pony
primitive P
  fun r[A: Any val](a: {(A): A} val): None => None

actor Main
  new create(env: Env) =>
    P.r({(x: U8): U8 => x})
```

The error said "no argument was given for any parameter whose type mentions 'A'". It now points at the argument and says "'A' could not be determined from the type of this argument, {(U8): U8} val^".

If the parameter types mentioned the type parameter only where no argument can determine it, such as `(A | None)`, the error said the type parameter wasn't mentioned at all:

```pony
primitive P
  fun r[A: Any val, B: Any val](a: (A | None), b: B): None => None

actor Main
  new create(env: Env) =>
    P.r(None, U8(1))
```

The error said "'A' is not mentioned by the type of any parameter of 'r'". It now says "'A' is mentioned by the type of a parameter of 'r', but only where no argument can determine it". When no argument is given for a parameter whose type could determine the type parameter, the error now says "no argument was given for any parameter whose type could determine 'A'" instead of "…whose type mentions 'A'".

## Check `\noalloc\` methods in default release builds

The compiler checks that a `\noalloc\` method doesn't allocate heap memory, either directly or through the functions it calls. The documentation says that this check runs in release builds. Before this fix, the check ran only in release builds made with `--thin-lto`. The default release build, `ponyc` with neither `-d` nor `--thin-lto`, linked a `\noalloc\` method that allocates and gave no error.

For example, a default release build of this program compiled, linked, and printed `3`:

```pony
actor Main
  new create(env: Env) =>
    env.out.print(_make(3).size().string())

  fun \noalloc\ _make(n: USize): Array[U8] =>
    Array[U8].init(0, n)
```

Now every release build runs the check. A default release build of this program fails to link with these errors:

```
function 'Main$box__make_Zo' is marked \noalloc\ but performs a heap allocation
function 'Main$ref__make_Zo' is marked \noalloc\ but performs a heap allocation
function 'Main$val__make_Zo' is marked \noalloc\ but performs a heap allocation
```

Debug builds (`-d`) still don't run the check.

This fix can stop a program that compiles today from compiling in a default release build. That happens when a `\noalloc\` method allocates, or reaches a call to a C function that the compiler doesn't know to be allocation-free. Most of these programs already failed to compile with `--thin-lto`.

This fix also corrects two wrong errors from ponyc builds without runtime bitcode. These builds rejected a `\noalloc\` method as an FFI call when the compiler moved its allocation to the stack, when the method stored a pointer (for example into an `Array[String]` element or a struct field), or when the method converted a pointer to an integer with `Pointer.usize()`. These builds also reported a method that did allocate as an FFI call instead of a heap allocation. Before this fix, these wrong errors appeared only with `--thin-lto`.

## Fix child processes inheriting the program's open files and sockets

A child process that you started with `StartProcess` got more than its stdin, stdout and stderr. It also got a copy of the files and sockets that your program had open at that moment, and of the pipes of other child processes that were starting at the same time. The child kept those files and sockets open until it exited. On Windows, your program then couldn't remove such a file or its directory while the child ran, even after the program closed the file.

## Child processes no longer get descriptors your program passes on

A child process that you start with `StartProcess` now gets only its stdin, stdout and stderr. It no longer gets a file or socket that your program opened through FFI and handed to the child by number, or one that your program itself inherited. For example, when your program runs under GNU make and make passes its jobserver to your program as inherited pipe descriptors (make before 4.4, or `--jobserver-style=pipe`), a sub-make that your program starts no longer gets them and runs one job at a time. A program path or working directory given as `/dev/fd/N` no longer works either, because the child closes descriptor N first. The process package has no way yet to pass other descriptors to a child. [#6869](https://github.com/ponylang/ponyc/issues/6869) tracks adding one.
## Fix misleading errors and a crash when type arguments can't be inferred

When the compiler can't infer the type arguments of a generic class or actor from a constructor call, it reports an error. Before this fix, the error named the constructor instead of the type, and its hint suggested a form that does not compile. For example:

```pony
class Foo[A: Any val]
  new create(a: Array[A] val) => None

actor Main
  new create(env: Env) =>
    let s: String = "hi"
    Foo(s)
```

The compiler reported two errors:

```
Error:
main.pony:7:5: could not infer the type arguments of 'create' from this call's arguments
    Info:
    main.pony:1:11: type parameter 'A' could not be determined
    main.pony:7:5: no argument was given for any parameter whose type mentions 'A'
    main.pony:7:5: write the type arguments explicitly, as in 'create[T](...)'
Error:
main.pony:7:5: not enough type arguments
    Info:
    main.pony:1:10: definition is here
    main.pony:7:5: type arguments are inferred only from the arguments of a constructor call
```

The type parameter `A` belongs to `Foo`, not to `create`. If you follow the hint and write `Foo.create[U8](a)`, the compiler reports "too many type arguments". The correct form is `Foo[U8](a)`. The second error said that `Foo` needs type arguments that are inferred only from the arguments of a constructor call. But the compiler had just tried to infer them from the arguments. So the two errors contradicted each other.

The compiler now reports one error:

```
Error:
main.pony:7:5: could not infer the type arguments of 'Foo' from this call's arguments
    Info:
    main.pony:1:11: type parameter 'A' could not be determined
    main.pony:7:9: 'A' could not be determined from the type of this argument, String val
    main.pony:7:5: write the type arguments explicitly, as in 'Foo[T](...)'
```

The hint now names the type in the same form as the call. For `Foo(...)`, the hint shows `Foo[T](...)`. For `Foo.make(...)`, it shows `Foo[T].make(...)`. For `Foo~make(...)`, it shows `Foo[T]~make(...)`. When the call includes a package name, the hint includes it too, as in `l.Foo[T](...)`. When the constructor has its own type parameters and the call writes type arguments for them, the hint shows `[...]` in their place, as in `Foo[T].make[...](...)`. The error for arguments that give conflicting types for a type parameter uses the same hint.

After a failed inference on a constructor call, the compiler no longer reports "not enough type arguments". When the type has default type arguments, the compiler uses them and still reports any errors that they cause.

This fix also corrects the error for a call to a generic method when an argument jumps away with no value. For example, `Bar.make(return)`, where `Bar.make` is `fun make[B: Any val](b: Array[B] val)`. Since type argument inference was added in 0.70.0, these calls went wrong. With `return`, ponyc printed only `Error: internal failure not reported`, with no location. With `error`, `break`, or `continue`, ponyc crashed. A generic constructor call such as `Foo(return)` printed only the misleading "not enough type arguments" error. These calls now get the same error message as a call to a non-generic method: "an argument can't be an expression that jumps away with no value".

## Fix a compiler crash when an object literal provides a trait that has an error

ponyc could crash with an assertion failure when an object literal provided a trait that had an error and ponyc checked the literal before the trait. This could happen when the literal was in a default argument, for example one that a call uses, or in an array literal whose type is `iso`, `trn`, or `val`, or a union of array types. For example, ponyc crashed on this program instead of reporting the error in `T`:

```pony
trait U
  fun m(): Array[Any val] iso^ => [object val is T end]

trait T
  fun t(): U8 => U16(1) as Array[U8]

actor Main
  new create(env: Env) => None
```

ponyc now reports the error in `T`. In those same places, ponyc now also stops at the first error inside an object literal, a lambda, or an `as` expression. It used to go on and report later errors in the same build. It now reports them after you fix the first one.

## Fix `or` `iftype` guards on a method's own type parameter

Previously, an `iftype` specialization guard using `or` failed to compile with `can't reuse name` when the guard constrained a type parameter declared on the method itself:

```pony
primitive P
  fun f[A: Any val](a: A): U8 => 0
  fun f[A: Any val](a: A): U8 iftype A <: U32 val or A <: U8 val => 1
```

This code now compiles, and calls to `P.f` dispatch to the specialization when a branch matches, the same as single-clause and `and` guards on method type parameters.

## Fix partial application of type alias constructors through package aliases

Previously, partially applying a constructor on a type alias imported through a package alias failed to compile with `cannot capture`:

```pony
// lib/lib.pony
class Ng
  new create(x: U8) => None

type NgA is Ng

// main/main.pony
use l = "../lib"

actor Main
  new create(env: Env) =>
    let f = l.NgA~create(1)
```

These partial applications now compile and run.

## Fix consumed-field check missing methods on union receivers

Previously, when a field was consumed and reassigned in the same expression (for example `c = u.do1(consume c)`), the compiler checked only one method on a union receiver `u`. Whether the compiler rejected a call depended on the order of the union's members, so a method on another union member could read or replace the consumed field and break reference capability safety. The compiler also skipped checking behavior calls on traits and interfaces, unions mixing behaviors with functions, `iftype`-specialized trait and interface methods, and constructor calls on type parameters after a field was consumed, and crashed or skipped checks when a called `fun box` method or a local or field read through a type alias or concrete-constrained type parameter accessed the consumed field.

The compiler now checks every member of a union receiver, including unions in type aliases, intersections, viewpoint-adapted types, and type-parameter constraints. It also rejects behavior calls and `iftype`-specialized method calls on traits and interfaces after a field is consumed, checks unions mixing behaviors with functions and constructor calls on type parameters, and rejects consumed-field reads inside `fun box` methods and local or field reads through type aliases or concrete-constrained type parameters.

## Reject unconsumable union and intersection types

Previously, ponyc dropped invalid members from union and intersection types instead of rejecting those types. In positions where types must be non-ephemeral (parameters, locals, fields, match captures, and array element types), ponyc dropped ephemeral members such as `iso^` and `trn^`. In `consume <cap>` expressions on a union or intersection, ponyc dropped members whose capability could not convert to `<cap>`.

Dropping those members caused two bugs:

- ponyc crashed with a segmentation fault when compiling a function that returns a parameter typed as a union of ephemeral types, such as `(String iso^ | Array[U8] iso^)`.
- ponyc dropped an unconvertible member in `consume <cap>` on a union, typing `consume box` on `(A ref | B tag)` as `A box^` even when the runtime value was a `B`.

ponyc now rejects any union or intersection type that contains an invalid member in non-ephemeral positions or in `consume <cap>` expressions. Previously, `consume <cap>` on a union with an unconvertible member compiled because ponyc dropped that member. ponyc now rejects that expression with `can't consume to this capability`. Narrow the variable to the convertible type before consuming, or consume to a capability that all members can convert to, such as `tag`.

Before:

```pony
let x: (A iso | B tag) = recover C end
let y = consume val x
```

After:

```pony
let x: A iso = recover C end
let y = consume val x
```

For destructive field assignment on an ephemeral receiver, such as `(consume c).f = ...` where `f` has type `(U8 | A ref)`, ponyc now preserves ephemeral union members (such as `A iso^` or `A trn^`) in the assignment's result type instead of dropping them.

## Fix duplicate scope errors in lambdas and object literals

Previously, when code inside a lambda, bare lambda, or object literal had a scoping error (such as redeclaring a local variable or writing an `iftype` whose subtype is not a type parameter), ponyc reported that error twice and also reported a false `can't reuse name` error for a method on the literal (such as a lambda's `apply`). When an implicit capture of a name inside a lambda or object literal failed (such as referencing an undefined variable or reading a field through a `tag` receiver), ponyc also reported a follow-on `can't find declaration` error for that name.

ponyc now reports each scoping or capture error in a lambda or object literal once, without the false method-name error or follow-on declaration error.

## Fix array literal element type inference with unconsumable candidates

Previously, non-empty array literals failed to compile when inferred from a union containing an array with an unconsumable element type (such as `Array[String iso^]` or `Array[(String iso^ | None)]`). For example, `let a: (Array[(A | B)] | Array[String iso^]) = [A; B]` and `let a: (Array[String iso] | Array[String iso^]) = [recover iso String end]` both failed to compile.

`ponyc` now excludes unconsumable element type candidates when inferring the element type of a non-empty array literal from multiple possible array types.

## Fix crash when capturing parameters or fields in default arguments or bare methods

Previously, `ponyc` crashed when a lambda or object literal captured a method parameter in a default argument (such as `fun f(a: U8 = ({() => a })()) => None`), a field in a default argument of a type defined after the call site, or a field in a bare method.

`ponyc` now reports the corresponding compile error (`can't reference a parameter in a default argument`, `can't reference 'this' in a default argument`, or `can't reference 'this' in a bare method`) instead of crashing.

## Fix tuple assignment duplicating iso references and double-evaluating receivers

Previously, a tuple assignment read every target on the left-hand side before writing any of them, and then evaluated each target a second time to write the new values. If two targets referred to the same variable or field (such as `(y, y) = ...` or `(c1.f, c2.f) = ...` when `c1 is c2`), the assignment returned two `iso` or `trn` references to the same object, breaking reference capability safety. If a target had a receiver expression with side effects (such as `(next().f, z) = ...`), the receiver ran twice, so the assignment could read the old value from one object and write the new value to another. In addition, destructuring a type alias for a union of tuples crashed the compiler.

Tuple assignments now evaluate and update each target once from left to right, returning each target's previous value in order so repeated targets do not duplicate references. Destructuring a type alias for a union of tuples now compiles instead of crashing the compiler.

## Reject don't-care local declarations in value position

Previously, `ponyc` accepted don't-care local declarations (`let _`, `let _: T`, `var _`, or `var _: T`) in value position during typechecking, and then either failed during code generation or silently evaluated an assignment to its right-hand side:

```pony
let y: (U32 | None) = (let _: (U32 | None) = U32(1))
let z: U32 = (let _: U32 = U32(1))
let p: (U32, U32) = ((let _: U32, x) = (U32(1), U32(2)))
let w: U32 = (var _: U32)
```

`ponyc` now rejects don't-care local declarations in value position at compile time with `can't read from '_'`, matching `_ = ...`.

## Fix compiler crash on consumed-field check with parameter or expression receiver

A Pony program can consume a `var` field and reassign it in the same expression. Previously, the compiler aborted with an assertion failure when the reassignment expression or a called method accessed a `var` field of the same name on a parameter or an expression receiver (such as `m.c` or `get_obj().c`). This abort happened even when the receiver had a different type with the same field name.

The compiler now compiles these `var` field accesses on different types instead of aborting. For an access on the consumed field's owner type that runs after the `consume`, the compiler reports an error, such as `can't use 'm.c' while 'c' is consumed, because the compiler can't tell them apart`, instead of aborting.

## Fix a trait's abstract method default argument being checked again in every subtrait

When a trait or interface provided another one that had an abstract method with a default argument, ponyc checked that default again in the providing trait, as code in the providing trait's package. A default that used a private name from its own package failed to compile as soon as a trait in another package provided its trait. And a bad default was reported once for every trait in the chain.

```pony
// lib/lib.pony
primitive _Priv
  fun v(): U8 => 1

trait T0
  fun g(x: U8 = _Priv.v()): U8
```

```pony
// main.pony
use l = "lib"

trait S1 is l.T0
```

This program failed with "can't lookup fields or methods on private types from other modules". It now compiles. ponyc checks the default once, where it is written. The same now holds for a method that a trait takes from two others that each give it a body.

## Fix compiler crash on uninitialized var in while conditions, tuple destructuring, and tuple matches

Previously, `ponyc` crashed with a segmentation fault when an uninitialized `var` declaration (such as `var x: U32`) appeared in a `while` condition, in the receiver expression of a union-of-tuples destructuring assignment, or in a value pattern of a tuple match against a union, intersection, or interface value (such as `Any`).

`ponyc` now compiles these expressions.

## Fix unreachable specialization check for `iftype` guards

Previously, the compiler could report a false `specialization is unreachable because a previous guard matches all the same types` error when `iftype` method specialization guards on a type parameter differed only by ephemerality or aliasing (such as `A` vs `A^` or `A` vs `A!`). Conversely, when a local specialization guarded a type parameter, the compiler did not reject an unreachable inherited specialization whose guard subject used a type alias to that same type parameter (such as `A` vs `Id[A]` or `(A, B)` vs `(Id[A], B)`, where `type Id[X] is X`).

The compiler now compares full guard subject types, including ephemerality, aliasing, and type aliases. Distinct specializations now compile, and the compiler rejects those unreachable specializations.

## Fix ephemeral intersection compatibility and viewpoint-adapted generic checks

Previously, assigning to a `var` field of a compatible intersection type through an ephemeral receiver, such as `(consume c).f = consume ab`, failed when viewpoint adaptation produced ephemeral `iso^` or `trn^` capabilities on multiple intersection members. `ponyc` aborted compilation on bare intersection fields and dropped the intersection member when the field was a union.

These assignments now compile.

`ponyc` now also rejects some generic viewpoint cases that previously compiled:

- For a generic value recovered to `val` (such as `let v = recover val get_t() end` where `T: I[T] #read`), `ponyc` now rejects assigning the `this->T` result of a `box` method on `v` back to `T`.
- When you instantiate a generic type with an aliased or ephemeral form of `T` alongside an unaliased `T` (such as `C[T!, T]` or `C[T^, T]` for `T: Any #send`), `ponyc` now rejects passing `T!` to a `this->T` parameter on `C[T!, T] trn` and rejects returning `this->T` as `T^` on `C[T^, T] trn`.

## Fix compiler abort when accessing nested fields on a type, package, or `__loc`

Previously, the compiler aborted when compiling an assignment to a nested field on a type, package alias, or `__loc` (`MyType.sub.c = 42`, `MyType[U32].sub.c = 42`, `pkg.MyType.sub.c = 42`, `pkg.NoSuchType.sub.c = 42`, or `__loc.a.b = 42`). It also aborted when compiling a read of such a field while reassigning a consumed field (such as `c = f(consume c, MyType.sub.c)`), or when compiling `consume` on an undeclared field of `this` (`consume this.nonexistent`) or on a field after `consume this`. When compiling `consume` on a field of a type, package alias, or `__loc` (`consume MyType.field`, `consume MyType.sub.c`, `consume pkg.MyType.sub.c`, or `consume __loc.a.b`), the compiler reported a spurious `consuming a field is only allowed if it is reassigned in the same expression` error after the non-local `consume` error. In addition, assigning a consumed field of `this` to a same-named field on another receiver (such as `other.c = consume c`) could pass the reassignment check without reassigning the field on `this`.

Valid nested field accesses on types, including package-qualified types, now compile. The compiler now reports compilation errors instead of aborting for invalid nested field accesses on types, package aliases, or `__loc`, and for `consume` on an undeclared field of `this` or after `consume this`. For `consume` on a field of a type, package alias, or `__loc`, the compiler no longer reports the spurious `consuming a field is only allowed if it is reassigned in the same expression` error. Assigning a consumed field of `this` to a same-named field on another receiver now fails with `consuming a field is only allowed if it is reassigned in the same expression`.

## Fix branch-order-dependent union types for control flow with untyped `_`

Previously, statement-position control flow with an untyped `_` branch (or a tuple containing `_`) produced different union types depending on branch order. Swapping branches could cause numeric literal inference to fail on valid code, or cause `ponyc` to accept an invalid `recover` capability. Separately, casting a concrete tuple to a tuple type containing `_` (such as `a as (_, String)`) reported `Cannot cast to same type` instead of `Cannot cast to subtype`.

`ponyc` now infers numeric literals and enforces `recover` capability checks consistently across control-flow constructs regardless of branch order, and reports `Cannot cast to subtype` for redundant casts to tuple types containing `_`.

## Fix consumed-field parent check allowing iso duplication and falsely rejecting unrelated fields

When a program consumes and reassigns a nested `var` field such as `inner.c`, the compiler previously allowed code to mutate or consume a parent object after consuming `inner.c` and before reassigning it. Code compiled when it reassigned or destructively read a parent field or local variable (such as `inner = repl`), consumed a parent through an alias, parameter, intermediate owner, local binding, or `this`, or mutated a parent in an earlier element of a tuple assignment. Because an assignment evaluates the right-hand side before the left-hand side, replacing `inner` with `repl` wrote the new value into `repl` and left the original `inner` holding a duplicate `iso` reference. Code also compiled without reassigning a consumed field when it consumed a field on the left-hand side of an assignment or assigned to a different field with the same name. When a field consume appeared inside an array literal, explicit lambda capture, or partial application, code could read the consumed field or mutate or consume a parent before reassignment. In addition, the compiler crashed when an assignment consumed and assigned again both a field and a local variable, and made a partial call after the field's `consume` whose error could leave the assignment. The compiler now rejects all of these invalid programs.

Several valid programs also previously failed to compile or crashed the compiler. Consuming an unrelated field whose name is a prefix of a consumed nested field's name (such as consuming `a` while `ab.c` is consumed) failed to compile. Nesting an assignment that consumes and reassigns a field inside the right-hand side of another such assignment could also fail to compile. Consuming an unrelated local variable in the same assignment or consuming a field through a tuple element (such as `pair._1.c`) could crash the compiler. All of these valid programs now compile.

The compiler also conservatively rejects reassigning or consuming a parent field with the same name on another instance of the same type (including a different generic instantiation, such as `Box[U32]` while consuming a field on `Box[U8]`) in the same assignment or in a called function, after the `consume`. If existing code fails with these errors, move the parent mutation or consume outside the assignment that consumes the field:

Before:

```pony
inner.c = (store(consume inner.c); inner = repl; make_c())
```

After:

```pony
inner.c = (store(consume inner.c); make_c())
inner = repl
inner.c = make_c()
```

## Fix unsound consume capability conversions on aliased references

`ponyc` previously accepted `consume iso`, `consume trn`, `consume ref`, `consume val`, and `consume box` on an aliased `iso!` reference, and `consume trn`, `consume ref`, and `consume val` on an aliased `trn!` reference. Programs could obtain readable, mutable, or immutable aliases while the original `iso` or `trn` reference stayed live and mutable, violating Pony's reference capability guarantees. The same invalid conversions compiled for generic type parameters constrained to `iso` or `trn` and for compound types (unions, tuples, type aliases, intersections, and arrows) containing `iso!` or `trn!`.

`ponyc` now rejects these invalid `consume <cap>` conversions with `can't consume to this capability`. Valid conversions (`consume tag` on `iso!`, `consume box` and `consume tag` on `trn!`), bare `consume`, and capability conversions on non-aliased references continue to compile.

## Fix subtyping of intersections with `\nosupertype\`, struct, or bare lambda members

`ponyc` accepted a value as `Any`, or as another interface with no methods, when the constraint of its type parameter combined only `\nosupertype\` classes. A `\nosupertype\` class can't be a subtype of a non-bare interface on its own, and neither can a combination of them.

`ponyc` now rejects these programs. For example, this code no longer compiles:

```pony
class \nosupertype\ N1
class \nosupertype\ N2

primitive P
  fun apply[T: (N1 val & N2 val)](n: T): Any val =>
    n
```

`ponyc` reports a subtype error at the conversion, such as `function body isn't the result type` or `right side must be a subtype of left side`.

`ponyc` also no longer rejects some `match` patterns that can match. In a generic function with type parameters `X: Any #any`, `A`, and `B`, matching a `Box[X]` against `let x: Box[(A | B)]` failed with `this pattern can never match`, although `A`, `B`, and `X` can all be the same type. The same happened for some arrows that contain type parameters. These patterns now compile, and the match is decided at run time.

## Fix ponyc merging runtime bitcode built for another target

When ponyc merged the runtime's bitcode into a program, it used the first `libponyrt.bc` on its search path, whatever target that file was built for. ponyc's own directory comes first, so a cross build used the runtime built for the machine ponyc runs on instead of the target's `libponyrt.bc` from `PONYPATH` or `--path`. On macOS, a build for the other architecture crashed during code generation.

ponyc now skips a `libponyrt.bc` built for a different architecture or OS than the program's target, or on macOS for a newer macOS version than the target, and keeps looking. If it finds none for the target's architecture and OS, it links `libponyrt.a` instead.

## Fix macOS programs built for a darwin target triple

When you passed a darwin target triple, such as `--triple arm64-apple-darwin22.0.0`, ponyc linked the program as if the Darwin version were the macOS version, so the program recorded macOS 22.0 as the oldest macOS it runs on. ponyc now links for the macOS version that the Darwin version maps to, macOS 13.0 in this example.
## Apply capability overrides on type aliases to type parameters

A capability written where you use a type alias is a capability override, such as `Id[A] tag` with `type Id[X] is X`. Such an override can apply to a type parameter. `ponyc` accepted that. It type-checked generic code with the written capability, but the code ran with the type argument's capability. So code could mutate a `val` object, read fields through a `tag`, or send a `ref` to another actor.

`ponyc` now applies such an override to the type argument, both when it type-checks the generic code and when it compiles it. With `type Id[X] is X`, a parameter `x: Id[A] tag` is a `tag` for every type argument, and a parameter `x: Id[A] ref` is a `ref` for every type argument. The override also applies at call sites. For example, with `class Mutator[A: TMut #any]` and `fun mutate(x: ref->Id[A] ref)`, a call to `Mutator[Foo val].mutate` with a `Foo val` argument compiled and let `mutate` change a `val` object. That call is now rejected, because the parameter is a `ref`. When the alias has a viewpoint, such as `V[T] ref` with `type V[X] is box->X`, the viewpoint applies on top of the override: `V[T] ref` is `box->(T ref)`. When a type parameter's type argument is a tuple, the override applies to each element. For example, if `class G[A: Any #any]` has a parameter of type `Id[A] val`, then in `G[(Foo ref, Foo ref)]` that parameter is a `(Foo val, Foo val)`. The same holds for a tuple type argument written directly, when the alias body isn't itself a tuple: with `type U[X] is (X | None)`, `U[(Foo ref, Foo ref)] val` is `((Foo val, Foo val) | None)`, where it used to leave the elements as `Foo ref`.

`ponyc` now rejects such an override where it applies to a type parameter in a constraint or an `iftype` condition, as in `U: Id[T] val`. Inside a nominal type's type arguments, as in `U: Array[Id[T] val]`, the override is a value's type and is accepted. A capability set, such as `fun f[T, U: Id[T] #read]`, gives `can't specify a capability for an alias to a type parameter`. A single capability, such as `fun f[T: Foo iso, U: Id[T] val]`, gives `can't specify a capability for an alias to a type parameter in a constraint`, or `... in an iftype condition` in an `iftype` condition, or `... in an iftype guard` in a method guard.

To keep such a type or method compiling, remove the type parameter whose constraint has the override, and write the alias with its capability where you used that parameter. Code that names the type or calls the method then passes one fewer type argument:

Before:

```pony
type Id[X] is X

trait T1[P: Any tag]

class C[A: Any #any, B: Id[A] val] is T1[B]
```

After:

```pony
type Id[X] is X

trait T1[P: Any tag]

class C[A: Any #any] is T1[Id[A] val]
```

## Fix object literals and lambdas that use consumed variables or variables with no value

`ponyc` accepted some programs that broke Pony's guarantees. Two actors could hold the same `iso` object, a `val` object could change, or the program could read a variable that had no value and crash. Each of these programs used an object literal or a lambda:

- Code after an object literal used a variable that the literal's field initialiser consumed.
- A field initialiser, a method of the literal, or a lambda capture read a variable or field before it had a value. The same happened for an object literal in a class's field initialiser.
- A field initialiser used `this` as a `ref` before the constructor had set every field.
- A lambda capture written without a value, such as `x` in `{()(x, y: U8 = (this.x = 1; 0)) => x}` inside a constructor, read the field `x` as if the capture values written after it had already run. Here `x` had no value until `y`'s capture value assigned `this.x`.

This program compiled. The `Sink` actor changed the `val` string after `Main` printed it:

```pony
actor Sink
  be sink(s: String iso, m: Main) =>
    s.append("-mutated")
    m.show()

primitive P
  fun keep(x: String iso, m: Main): String iso^ =>
    object let y: None = Sink.sink(consume x, m) end
    x

actor Main
  let _env: Env
  let _a: String val

  new create(env: Env) =>
    _env = env
    _a = P.keep(recover String .> append("orig") end, this)
    _env.out.print("val now: " + _a)

  be show() =>
    _env.out.print("val after sink mutated it: " + _a)
```

`ponyc` now checks each variable that an object literal's field initialisers and methods use, and each variable that a lambda's captures and body use. It checks whether the variable has a value, and whether it was consumed, where the literal or lambda is written. It rejects these programs. In most cases the error points at the use of the variable. For a consume in a loop, the error says that the variable is consumed when the loop exits. For `this` before every field is set, `this` is `tag` in the initialiser, so the error is a capability error at the use of `this`.

Some correct programs that `ponyc` rejected now compile:

- An object literal consumes a variable in one branch of an `if`, and the other branch consumes it too.
- An object literal or a lambda captures a local that the code consumes later.
- A method of an object literal, or a lambda's body, uses a field, and the code consumes `this` later.
- A lambda has a capture value that reads `x` before a later capture value that consumes `x`, as in `{()(a: U8 = x, w: U8 = (consume x; 0)) => a}`.
- A field initialiser of an object literal that isn't an actor assigns a local or field and the code after the literal uses it, or it assigns a field and a method of the literal uses it.
- Two field initialisers of an object literal, or two object literals in the same block, declare locals with the same name. A local declared later in the same block can also have that name.
- Two capture values of a lambda declare locals with the same name. A local declared later in the same block can also have that name.
- A lambda's capture value declares a local with the same name as a method of the enclosing type.
- A lambda capture has the same name as a field that has no value yet, as in `{()(f: U8 = 1): U8 => f}` in a constructor before `f` is set.
- A field initialiser consumes a field of another object that the enclosing assignment reassigns, as in `a.b = (object let t: C iso = consume a.b end; recover C end)`.
- A lambda's capture value consumes a field that the enclosing assignment reassigns, and the lambda's body assigns the result of a partial call inside `try`.

`ponyc` also no longer crashes on some programs that use a local after the expression that declares it. The local is declared inside the receiver or an argument of a partial application, or inside the receiver of a call to a generic method. For example, `ponyc` crashed on this program:

```pony
primitive C
  fun f(a: U8, b: U8): U8 => a + b

primitive P
  fun apply(): U8 =>
    let g = C~f((let q: U8 = 1; q))
    q
```

`ponyc` now reports that it can't find `q`, because a local declared in a sub-expression is visible only in that sub-expression.

`ponyc` also no longer crashes on these programs:

- An `iftype` in a field initialiser of an object literal in a trait's generic default method.
- A lambda capture written without a value names a local that an earlier capture value declares, as in `{()(a: U8 = (let q: U8 = 1; q), q) => None}`. `ponyc` now reports a name reuse error instead of crashing.
- A capture value for `_` declares a local, and code after the lambda uses it. `ponyc` now reports that it can't find the local, because the local is visible only in the capture value.
- An `iftype` in a lambda's capture value, as in `{()(c: U8 = iftype A <: U8 then 1 else 2 end): U8 => c}` in a generic method.

## Make a local in an object literal's field initialiser or a lambda's capture value visible only there

A local that an object literal's field initialiser declares is now visible only in that initialiser. The same applies to a local that a lambda's capture value declares. A later field initialiser, a later capture value, and code after the lambda can't use the local. `ponyc` reports `can't find declaration` or `cannot capture`. In most cases the error also points at the local's declaration.

```pony
// Before: compiled. Now: can't find declaration of 't'
let o = object
  let a: U8 = (let t: U8 = 1; t)
  let b: U8 = t
end

// After: declare the local before the literal
let t: U8 = 1
let o = object
  let a: U8 = t
  let b: U8 = t
end
```

```pony
// Before: compiled. Now: can't find declaration of 'q'
let l = {()(a: U8 = (let q: U8 = 1; q), b: U8 = q): U8 => a + b}

// After: declare the local before the lambda
let q: U8 = 1
let l = {()(a: U8 = q, b: U8 = q): U8 => a + b}
```
## Fix `break` computing its value after the `then` clauses run

A `break` with a value ran the `then` clauses of the `try` blocks it left, and the `dispose()` calls of the `with` blocks it left, before it computed the value. A `return` computes its value first. If a `then` clause consumed or changed a variable that the value read, the value came from the variable after that change. A value read from a consumed `iso` this way was garbage. If computing the value raised an error, the `then` clause or the `dispose()` call ran a second time on the way to the error handler, and a `return` inside the value ran them a second time on the way out of the method. Now a `break` computes its value first, as a `return` does:

```pony
let v = while true do
  var x: String iso = recover String .> append("ab") end
  try
    break x.size() // Now 2. Before, it read `x` after the then clause.
  then
    keep = consume x
  end
else
  0
end
```

## Fix a compiler crash, a hang, and a rejected valid program with type aliases

Assigning a number literal to a variable whose type is a generic type alias could crash or hang the compiler. Each of these assignments did:

```pony
type Q1[X] is X
type Q2[X] is X
type B[Y] is Y
type A[X] is B[X]
type P[X, Y] is (X | Y)
type V[X] is box->X

actor Main
  new create(env: Env) =>
    let q: Q2[Q1[U32]] = 42
    let a: A[U32] = 42
    let p: P[U32, U32] = 42
    let v: V[U32] = 42
```

They now compile.

The compiler also rejected some valid calls to a generic method whose parameter type is a union of two type parameters. This happened when the type arguments used type aliases that have the same name in two different modules:

```pony
use a = "a" // defines `type Foo is U8`
use b = "b" // defines `type Foo is String`

primitive P
  fun f[A, B](x: (A | B)): (A | B) => x

actor Main
  new create(env: Env) =>
    let arr: Array[b.Foo] = Array[b.Foo]
    P.f[Array[a.Foo], Array[b.Foo]](arr)
```

This call failed with `argument not assignable to parameter`. It now compiles.

## Fix match patterns that are sequences of more than one expression

A pattern in a `match` can be a sequence of expressions, such as `(env.out.print("checking"); U32(1))`. Like any sequence, it runs each expression in order, and its value is the value of the last one. The match compares the subject with that last value.

Before this fix, some of these patterns made `ponyc` abort with an assertion failure. In a tuple pattern, an element that was a sequence was compared using its first expression instead of its last, and its other expressions never ran. The compiler counted a tuple element such as `(true; true)` as covering both `true` and `false`, and the program then took that case when the element was `false`. A pattern whose earlier expressions had a type without an `eq` method, such as `(env; U32(1))`, failed to compile.

```pony
match (U32(1), U32(2))
| (U32(1); U32(99), U32(2)) =>
  // Before: compared U32(1) and took this case.
  // Now: compares U32(99) and doesn't take this case.
  None
end
```

A sequence pattern runs at the same point as any other value pattern. When the subject's type can't match the pattern's type, the pattern doesn't run. In a tuple pattern, the elements are checked from left to right, and the check stops at the first element that doesn't match.

A match whose only `Bool` case is a sequence ending in `true` no longer covers `false`. If the match is marked `\exhaustive\`, it now fails with "match marked \exhaustive\ is not exhaustive". Otherwise, the match's type now includes `None`, so code such as `let r: U32 = match ...` fails with "right side must be a subtype of left side". Add a case for `false` or an `else`:

```pony
// Before: compiled, and took the first case when b was false.
let r: U32 = match (b, x)
| (true; true, let y: U32) => y
end

// Now:
let r: U32 = match (b, x)
| (true; true, let y: U32) => y
| (false, let y: U32) => y + 1
end
```

A match with one case that is a sequence ending in `true` and another that is a sequence ending in `false` used to fail with "match contains unreachable cases". It now compiles.

## Update to LLVM 23.1.7

We've updated the LLVM version used to build Pony from 23.1.3 to 23.1.7.

## Only accept a tuple as `Any` when each of its elements is

A tuple is now a subtype of `Any`, or of another interface with no methods, only when each of its elements is a subtype of that interface on its own. Before, the compiler checked only the tuple's capability and accepted any elements. A struct, a bare lambda, a `\nosupertype\` type and an unconstrained type parameter are not subtypes of `Any` on their own, but a tuple that held one was accepted as a subtype of `Any`.

That caused crashes. Matching a tuple with a bare lambda element out of `Any val` segfaulted. Sending a tuple with a struct element to an `Any val` parameter hung, or segfaulted in the garbage collector. A tuple pattern with a `\nosupertype\` element, matched against `Any`, made `ponyc` abort with an assertion failure. That pattern now fails to compile with a capability error when capabilities do not allow the match, a missing-descriptor error when an element lacks a descriptor, and "this pattern can never match" otherwise.

Some programs that still compile now behave differently at run time. An `iftype` that tests a type parameter against `Any` now takes its `else` branch when the type argument is such a tuple. A match whose operand is a union that holds such a tuple no longer takes an `Any` case for that tuple. It takes another case that matches, or its `else` branch.

A match whose value is used, and that relied on an `Any` case to cover such a tuple, is no longer exhaustive, so it now fails to compile. So does a tuple type argument with such an element, when the type parameter is constrained by `Any`, as in `Promise[A: Any #share]`. So does code that puts such a tuple into `Any`:

```pony
struct S

actor Sink
  be take(a: Any val) => None

actor Main
  new create(env: Env) =>
    // Before: compiled, and could hang or crash at run time.
    // Now: "argument not assignable to parameter", because the element
    // S val^ is not a subtype of Any val^.
    Sink.take((recover val S end, U64(3)))
```

```pony
// After: the parameter names the tuple's element types.
actor Sink
  be take(a: (S val, U64)) => None
```

For a struct, bare lambda or `\nosupertype\` element, pass the tuple through a type that names its elements, such as `(S val, U64)`, instead of `Any`. You can also wrap a struct in a class and put the class in the tuple. `Pointer[A]` and `NullablePointer[A]` are structs, so a tuple such as `(Pointer[U8], USize)` from FFI code needs the same change. A type parameter element needs a constraint that makes it a subtype of `Any`:

```pony
// Before: compiled. Now: "function body isn't the result type", because
// the element A is not a subtype of Any tag.
fun f[A](a: A): Any tag => (a, U32(1))

// After:
fun f[A: Any #any](a: A): Any tag => (a, U32(1))
```

## Fix compiler crash on `as` with a tuple of only `_`

Casting a value with `as` to a tuple whose elements are all `_`, such as `a as (_, _)`, crashed the compiler with a segmentation fault when the value's type wasn't already a subtype of that tuple type. The compiler now reports `Cannot treat value as "don't care"`.

## Fix false "this pattern can never match" for type arguments that hold type parameters

In generic code, `ponyc` rejected some match patterns with "this pattern can never match", although some choice of type arguments for the type parameters makes the pattern match. These cases are fixed:

`ponyc` rejected a pattern such as `Box[Bar[A]]` against an operand `Box[X]` when `X` is a type parameter and `Bar[A]` can satisfy `X`'s constraint for some `A`. This happened when the constraint is an interface that `Bar[A]` provides only for some `A` (`X: HasM`), a generic trait that `Bar` provides (`X: Tr[U32]` with `class Bar[T] is Tr[T]`), `Bar` itself (`X: Bar[U32]`), or a union or intersection of these.

```pony
interface HasM
  fun m(): U32 ?

class Bar[T]
  fun m(): T ? => error

class Box[T]

primitive P
  fun test[X: HasM, A](b: Box[X]): Bool =>
    match b
    | let x: Box[Bar[A]] => true  // Before: "this pattern can never match"
    else
      false
    end
```

`ponyc` also crashed with a stack overflow on some patterns whose type arguments tie type parameters to each other, such as `Foo[A, B, A]` against `Foo[Bar[B], Bar[A], B]` or against `Foo[(B | U8), (A | U8), U16]`. The first one now compiles, and for the second one `ponyc` reports "this pattern can never match".

## Fix `DoNotOptimise.observe` not keeping writes

`DoNotOptimise.observe()` is meant to stop the compiler from removing writes to an object that you passed to `DoNotOptimise.apply`. With full LTO, the compiler could still remove such a write when a later write to the same field followed the `observe()` call, so a benchmark could measure less work than its code does. For example, the first assignment below could be removed:

```pony
DoNotOptimise[Cell](cell)
cell.x = n + 7
DoNotOptimise.observe()
cell.x = n + 9
DoNotOptimise.observe()
```

Both writes now stay. Reads of an object after you pass it to `DoNotOptimise.apply` also stay: the compiler no longer reuses a value that it read before the call.
## Fix file descriptor leak in Directory.entries

On Linux and the BSDs, `Directory.entries` leaked a file descriptor each time it failed to open the directory listing after it opened the directory itself. The usual cause of that failure is running out of memory. Each failed call kept one descriptor open for the life of the program. `Directory.entries` now closes the descriptor before it raises an error.

## Build LLVM from a source archive

You can now build ponyc from a source archive or a Git checkout. The libraries build downloads the pinned LLVM release archive and verifies its SHA-256 before applying Pony’s patches. If you built the libraries before this change, rerun `cmake -P lib/build-libs.cmake` once to install the compiler-rt sources. To develop a patch or bisect LLVM, run `cmake -DPONYC_LLVM_SOURCE_DIR=/path/to/llvm-project -P lib/build-libs.cmake`.

## Fix sending a union of tuples to a behaviour that takes a tuple

ponyc failed with "Module verification failed: Invalid operand types for ICmp instruction" when a program sent a value whose type is a union of tuples to a behaviour whose parameter is a tuple. The same happened when such a value was an element of a tuple argument. These programs now compile and run.

```pony
primitive Make
  fun apply(): ((U8, String val) | (U8, Array[U8] val)) =>
    (1, "a")

actor Receiver
  be take(t: (U8, Any val)) => None

actor Main
  new create(env: Env) =>
    Receiver.take(Make())
```

## Fix `\noalloc\` checks and chained calls for generic methods

ponyc aborted when a `\noalloc\` method called a generic method through an interface or trait:

```pony
interface Runnable
  fun run[A](): U32

class C
  fun \noalloc\ go(r: Runnable): U32 =>
    r.run[U8]()
```

ponyc now reports "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method". If the generic method is itself `\noalloc\`, the call now compiles.

A `\noalloc\` method could also call a generic behaviour through an interface, as in `n.notify[U8]()`, without the error that the same call to a non-generic behaviour gets. ponyc now reports it.

Assigning a chained call to a generic behaviour, as in `a.>b[U8]()`, to a variable of the actor's type failed with "right side must be a subtype of left side", and chaining another call on it failed with "can't lookup by name on a function type". Both now compile.

## Fix `--ponygcfactor` accepting NaN, infinity, and malformed numbers

`--ponygcfactor nan`, `--ponygcfactor inf`, and values with trailing characters such as `--ponygcfactor 1.0x` were accepted. With `nan` or `inf`, the next collection threshold was undefined; on x86-64 an actor stopped collecting garbage after its first collection, so a program that allocates steadily could grow without bound. A non-number such as `abc` was reported as "can't be less than 1.0".

The runtime now rejects all of these, and values too large to represent such as `1e400`, with "--ponygcfactor must be a finite number of at least 1.0". Values below 1.0 are still rejected, with the same new message. Setting `ponygcfactor` to NaN, infinity, or a value below 1.0 in `runtime_override_defaults` is now rejected at startup with "ponygcfactor must be a finite number of at least 1.0".

Very large finite factors, such as `1e300`, are still accepted. With such a factor, an actor effectively never collects garbage again after its first collection, as before.

## Fix some rejected calls, crashes and lost messages with intersection types

When two members of an intersection had the same method with different receiver capabilities, `ponyc` could reject a call that one of them allows. Listing the members in the other order made the same call compile:

```pony
interface Reset
  fun ref set(x: U8)
  fun name(): String
interface Share
  fun val set(x: U8)
  fun size(): USize

primitive P
  fun a(x: (Reset ref & Share ref)) => x.set(1) // compiled
  fun b(x: (Share ref & Reset ref)) => x.set(1) // "receiver type is not a subtype of target type"
```

Now `ponyc` uses the method of a member that the receiver is allowed to call, so both compile. That includes the `eq` method that `match` calls when a pattern is a value whose type is an intersection. When the receiver can call more than one of them and they take different types, the order of the members can still decide which arguments the call accepts.

In generic code, a call on an intersection could also crash `ponyc`, crash your program, or lose a message to an actor, for some type arguments. We fixed the cases that came from using one member's method for the whole intersection.

`ponyc` also crashed if one member had the method as a bare function (`fun @set`) and another had it as an ordinary one, or if only one of them had type parameters. Those programs now compile.

## Fix compiler crash when a `fun tag` implements an interface's `fun iso` or `fun trn`

`ponyc` could crash when you called a `fun iso` or `fun trn` method through an interface or a trait and the class behind it had a `fun tag` that returns a narrower type or takes a wider one:

```pony
interface Closer
  fun iso close(): (Bool | None)

class File
  fun tag close(): Bool => true

primitive P
  fun apply(x: Closer iso) => (consume x).close()
```

Programs like this now compile.

## Fix wrong values and crashes when two interfaces pass different unions of tuples to one method

When a class's method took a tuple, and the program called that method through two interfaces whose own methods each took a union of different tuples, one of the calls could pass garbage to the method or crash the program:

```pony
interface Named
  fun ref add(x: ((U8, (String | None)) | ((U8 | None), String)))

interface Numbered
  fun ref add(x: ((None, (String | None)) | ((U16 | None), None)))

class Table
  fun ref add(x: ((U8 | U16 | None), (String | None))) => None

primitive P
  fun name(x: Named ref) => x.add((7, "seven"))
  fun number(x: Numbered ref) => x.add((U16(9), None)) // could pass garbage
```

Now each tuple reaches the method with the values that you passed.

## Record the SDK version in macOS programs

ponyc linked macOS programs without an SDK version, so `otool -l` showed `sdk n/a` in the program's `LC_BUILD_VERSION`. At run time, macOS system libraries compare that version against fixed SDK versions to select a behavior, and a program with no SDK version got the oldest behavior. ponyc now records the version of the SDK it links against. If the SDK has no valid `SDKSettings.json`, ponyc records the macOS version the program targets instead, and it prints a warning when the file exists but is not valid.

## Fix compiler crash on a receiver error through a `tag` viewpoint

ponyc aborted instead of reporting an error when a method was called on a receiver whose type views through `tag`, or through a type parameter that can be `tag`, and the receiver's capability didn't allow the call:

```pony
class Foo
  fun ref bar() => None
  fun f(x: tag->Foo ref) => x.bar()
```

ponyc now reports "receiver type is not a subtype of target type".

## Stop the LLVM target triple warning with a darwin `--triple`

When you compiled with a darwin target triple, such as `--triple arm64-apple-darwin22.0.0`, LLVM printed a "Linking two modules of different target triples" warning on every compile that merged the runtime bitcode. The runtime and the program are built for compatible macOS versions, so the warning was noise. ponyc no longer prints it.

## Fix `and` and `or` not short-circuiting on an alias of `Bool`

When the left side of `and` or `or` had a type that is an alias of `Bool`, the right side always ran, even when the left side's value alone gave the result. A guard such as `ready and risky()` called `risky()` even when `ready` was false.

```pony
type MyBool is Bool

actor Main
  new create(env: Env) =>
    let ready: MyBool = false
    ready and risky(env)

  fun risky(env: Env): Bool =>
    env.out.print("risky ran")
    true
```

Before, this printed `risky ran`. Now it prints nothing. The right side of `and` runs only when the left side is `true`, and the right side of `or` only when the left side is `false`, the same as for `Bool`.

Operators on a value whose type is an alias of a number or `Bool` also evaluated the right operand before the left one, the reverse of the type the alias names. With `var x: MyI = 1` and `type MyI is I32`, `x + (x = 5)` gave `6` instead of `2`. These operators now evaluate the left operand first, the same as for the type the alias names.

## Fix `Platform.riscv()` and `ifdef riscv`

`Platform.riscv()` failed to compile with "unimplemented compile intrinsic", and `ifdef riscv` was rejected with `"riscv" is not a valid platform flag`, on every target. Both now work: they are true when compiling for a RISC-V target and false otherwise, like `Platform.x86()` and `Platform.arm()`.

Because `riscv` is now a platform flag, it can no longer be used as a user build flag, as `x86` and `arm` already cannot: `ifdef "riscv"` now fails with `"riscv" is not a valid user build flag`.

## Fix integer runtime options accepting malformed values

The integer runtime options, such as `--ponymaxthreads`, `--ponyminthreads`, and `--ponygcinitial`, ignored trailing characters and read a value that wasn't a number as 0. `--ponymaxthreads=4x` ran with 4 threads, and `--ponyminthreads=abc` ran with 0. A value above 2147483647 was read as a different number, depending on the platform.

The runtime now rejects malformed values. For a value that isn't a whole number, it prints "must be a whole number" and exits. For a value larger than the option's type holds, it prints "is too large" and exits. Values below an option's minimum get the same messages as before. Values above 2147483647 that fit the option's type are now read exactly.

`--ponytracingflightrecorderbuffer`, and `ponytracingflightrecorderbuffer` in `runtime_override_defaults`, now have an upper limit of 2^60 events on 64-bit and 2^29 on 32-bit. A larger size is rejected with "is too large". Before, in flight recorder mode, such a size could overflow the calculation of the buffer's size, and the flight recorder then wrote past the end of the buffer.

An error for `--ponytracingflightrecorderbuffer` named the wrong option: `--ponytracingflightrecorderbuffer=0` reported "--ponytracingmode can't be less than 1". Errors now name the option that was given.

## Reject an out-of-range ponygcinitial set through RuntimeOptions

`--ponygcinitial` on the command line already rejected an exponent at least the machine's pointer width in bits, but the same value set in `@runtime_override_defaults` was accepted. The program then ran with an undefined initial garbage collection threshold. On x86-64, `rto.ponygcinitial = 64` gave a 1-byte threshold, so an actor that had allocated any memory ran garbage collection at every opportunity instead of deferring it. Such a value is now rejected at startup with "ponygcinitial is too large".

## Fix --ponynoscale having no effect and accepting ponyminthreads in RuntimeOptions

`--ponynoscale` is supposed to keep every scheduler thread active. When `--ponymaxthreads` wasn't also given, it had no effect: idle scheduler threads still suspended. Setting `ponynoscale` in `@runtime_override_defaults` without also setting `ponymaxthreads` had the same problem. Both now keep all scheduler threads active, whether the thread count is given or defaults to the number of cores.

Setting both `ponynoscale` and a nonzero `ponyminthreads` in `@runtime_override_defaults` is now rejected at startup with "ponyminthreads & ponynoscale are mutually exclusive", as `--ponynoscale` and `--ponyminthreads` already were on the command line. Before, `ponyminthreads` was silently ignored. Remove one of the two settings:

```pony
// Before: now rejected at startup
fun @runtime_override_defaults(rto: RuntimeOptions) =>
  rto.ponynoscale = true
  rto.ponyminthreads = 1

// After
fun @runtime_override_defaults(rto: RuntimeOptions) =>
  rto.ponynoscale = true
```

## Reject out-of-range runtime options set through RuntimeOptions

Several runtime options set in `@runtime_override_defaults` were accepted outside the range the command line allows, and the runtime adjusted them where it used them. A program with one of these values now prints the same message the command line gives, without the leading `--`, and exits with code 255 before `Main` runs:

- `ponysuspendthreshold` above 1000 was treated as 1000. Now: "ponysuspendthreshold can't be more than 1000". 0 is still accepted; it is the value when the field isn't set, and it means the default of 1 ms.
- `ponycdinterval` outside 10 to 1000 was moved into that range. Now: "ponycdinterval can't be less than 10" or "ponycdinterval can't be more than 1000".
- `ponygcfactor` below 1.0 was treated as 1.0. NaN or infinity left the next collection threshold undefined, and on x86-64 an actor stopped collecting garbage after its first collection. Now: "ponygcfactor must be a finite number of at least 1.0".
- `ponyprintstatsinterval` of 0 printed scheduler stats continuously, with no delay between prints, in a build with runtime stats. Now: "ponyprintstatsinterval can't be less than 1 second".
- `ponytracingflightrecorderbuffer` of 0 was treated as 1. Now: "ponytracingflightrecorderbuffer can't be less than 1".

To keep the old behavior, set the value the runtime used to substitute:

```pony
// Before: started with a cycle detection interval of 1000 ms
fun @runtime_override_defaults(rto: RuntimeOptions) =>
  rto.ponycdinterval = 5000

// After
fun @runtime_override_defaults(rto: RuntimeOptions) =>
  rto.ponycdinterval = 1000
```

## Fix the pool_memalign allocator continuing after an allocation fails

In a ponyc built with `PONY_USES=pool_memalign`, a release build kept running after the system refused an allocation, and then used an invalid pointer. A debug build stopped with an assertion failure. Now both print "out of memory" and stop, as the default allocator does.

## Fix lost errors inside bad named arguments during type argument inference

Since 0.70.0, when a call that infers type arguments had a bad named argument, ponyc reported the named-argument error and dropped all errors inside that argument's expression. The problem affected unknown parameter names, duplicate named arguments, and `update` sugar on a generic `update` method with no `value` parameter, across generic method calls, constructor calls, method chains, and partial applications.

For example, ponyc previously reported only `not a parameter name` for this call:

```pony
primitive M
  fun m[B: Any val](b: B) => None

actor Main
  new create(env: Env) =>
    M.m(where c = "".nope())
```

Now ponyc also reports `couldn't find 'nope' in 'String'`, matching calls that do not infer type arguments.

## Fix missing stack guard pages on pinned runtime threads

On Linux with libnuma installed, the stacks of pinned runtime threads had no guard page below them. Two of them could sit next to each other in memory, and a thread that overflowed its stack wrote into the other thread's stack instead of crashing. This affected scheduler threads under `--ponypin`, and also the ASIO thread with `--ponypinasio` and the tracing thread with `--ponypintracingthread`, both of which also need `--ponypin`. Each of these stacks now has at least the same guard below it as the stack of a thread that isn't pinned, so an overflow that reaches it crashes the program.

## Fix constructor and Platform calls skipping their receiver expression

A constructor called on an expression, or a `Platform` method called on one, didn't run that expression, so its side effects never happened. Before this fix, none of these receivers ran:

```pony
(env.out.print("printed now"); C).create()
make_c(env).create() // make_c(env) runs now
(env.out.print("printed now"); Platform).linux()
```

The compiler still checked the expression as if it ran. An assignment in the receiver could make it accept a program that gives away the same object twice. The receiver now runs. A receiver that only names something, such as a field in its own initialiser (`let m: Map[String, U8] = m.create()`), is still used only for its type.

## Report private type and constructor errors when constructor type argument inference fails

Since 0.70.0, when a constructor call named a private type or a private constructor from another package and ponyc could not infer the type arguments, ponyc reported only the inference failure (with a hint to write explicit type arguments). ponyc did not report that the type or constructor is private. For a bare reference to a private generic type without type arguments from another package, ponyc also reported `not enough type arguments` instead of the private-type error.

For example, with `class _Foo[A: Any val]` (`new create(a: Array[A] val)`) and `class Foo[A: Any val]` (`new _make(a: Array[A] val)`) in package `lib`, ponyc previously reported `could not infer the type arguments` for both calls below:

```pony
use l = "lib"

actor Main
  new create(env: Env) =>
    l._Foo("s")
    l.Foo._make("s")
```

Now ponyc reports `can't access a private type from another module` for `l._Foo("s")` and `can't lookup private methods from outside the module` for `l.Foo._make("s")`, matching explicit-type-argument and non-generic calls.

## Fix a lambda capture of a field being rejected when a later capture value consumes `this`

A lambda capture without a value that names a field was rejected if a later capture value consumed `this`, although the capture reads the field before the consume:

```pony
class C
  var x: U8 = 3
  fun iso f(): U8 =>
    let l = {()(x, a: C iso = consume this): U8 => x + a.x}
    l()
```

This was rejected with "can't use a consumed 'this' in an expression". It now compiles, as the same lambda written with a capture value (`y: U8 = x`) already did. A capture that comes after the consume, and a use of the field in the lambda's body, are still rejected.

## Report constructor chaining and missing member errors on generic types

Previously, the compiler reported "not enough type arguments" with the hint "type arguments are inferred only from the arguments of a constructor call" when chaining a constructor on a generic type without explicit type arguments (`Foo.>make(U8(1))`) or referencing a nonexistent member (`Foo.nope(U8(1))`, `Foo~nope(U8(1))`, `Foo.>nope(U8(1))`, or `Foo(U8(1))` when `Foo` has no `create`).

Now, for a generic type without explicit type arguments, the compiler reports "can't do method chaining on a constructor" for constructor chaining (or "can't lookup private methods from outside the module" for a private constructor from another module), and "couldn't find '...' in '...'" when the named member does not exist.

## Fix building ponyc with gcc 10

Building ponyc with gcc 10.2, the compiler that Debian 11 and the 64-bit Raspberry Pi OS built on it ship, stopped with a `-Wconversion` error in `src/libponyc/type/subtype.c`. ponyc now builds with it.

## Fix a memory leak when a process fails to start on Windows

On Windows, each time `ProcessMonitor` failed to start a process, for example because of a bad executable format, an invalid working directory or access denied, the runtime leaked the buffer holding Windows' error message. A program that kept retrying a failing spawn grew without bound. A failed start no longer leaks memory.

## Fix a false second error after a default argument that doesn't type-check

When a method's default argument didn't type-check, ponyc reported that error and then, in some places, a second error that wasn't true:

- a call on a union or intersection receiver also reported "couldn't find" the method;
- a `match` on structural equality also reported "this pattern element doesn't support structural equality";
- an empty array literal passed to the method also reported "an empty array literal must specify the element type or it must be inferable from context";
- a lambda passed to the method also reported "a lambda parameter must specify a type or be inferable from context".

ponyc now reports only the default argument's error.

## Fix a crash on a lambda capture with no type and a literal value

`ponyc` crashed when a lambda capture had no type and its value was a literal or an expression whose type comes only from literals, such as `{()(d = 1) => d}`, `{()(d = (1, 2)) => d}` or `{()(d = [1; 2]): USize => d.size()}`. An array literal with an element type, such as `{()(d = [as U8: 1; 2]): USize => d.size()}`, also crashed.

Now a capture value with no type gets its type the same way a local does. `{()(d = [as U8: 1; 2]): USize => d.size()}` compiles. `{()(d = 1) => d}` and `{()(d = [1; 2]): USize => d.size()}` get the same "could not infer literal type, no valid types found" error as `let d = 1`. Give the capture a type, such as `{()(d: U8 = 1): U8 => d}`, to use a literal there.

## Keep untyped lambda parameter inference when a generic call fails

Previously, when a generic method or constructor call failed before its type arguments were applied (for example, because of too many arguments, a bad named argument, failed inference, or a constraint violation), the compiler reported a fatal error ("a lambda parameter must specify a type or be inferable from context") on an untyped lambda argument even when the callee parameter's written lambda type did not use any type parameter. Because that error is fatal, the compiler stopped before reporting later errors in the program.

Now, the compiler infers an untyped lambda argument's parameter and return types from the callee parameter's concrete lambda type even when the enclosing generic call fails, and continues reporting subsequent errors in the program.

## Fix rejection of a default method declared after two or more `iftype` specializations

`ponyc` rejected a method with two or more `iftype` specializations declared before its default, with "overloaded 'f' has no default method (without a guard)", even though the default came later:

```pony
class C[A: Any val]
  fun f(): U8 iftype A <: U8 => 1
  fun f(): U8 iftype A <: U16 => 2
  fun f(): U8 => 0
```

The default can now come anywhere among its specializations. Two or more specializations with no default at all are still rejected with that error.

## Fix a crash when a method has the same name as a field declared before it

`ponyc` crashed when a type declared a field and then a method with the same name:

```pony
class C
  let f: U8 = 0
  fun f(): U8 => 1
```

It now reports "can't reuse name 'f'", the same error it gives when the method comes first. A method with the same name as a package alias from `use f = "..."` crashed the same way and now gets the same error.

## Fix a crash when assigning a type-parameter field read through a receiver that isn't `ref`

`ponyc` crashed instead of reporting a type error when an assignment's right side read a field whose type is a type parameter through a `box`, `val`, `trn` or `iso` receiver:

```pony
class C[T: Any ref]
  var f: T
  var g: T

  new create(f': T, g': T) =>
    f = consume f'
    g = consume g'

  fun ref q(o: C[T] box) =>
    f = o.g
```

`o.g` has the type `box->T`, which isn't a `T`. `ponyc` now reports "right side must be a subtype of left side", with a note that the receiver viewpoint-adapts the field's type.

## Fix bare types being accepted as union or intersection types

Bare types, such as bare lambdas, have no runtime type descriptor and cannot be used as union or intersection types. Previously, `ponyc` accepted a bare type as a union or intersection type in some type-checking paths, including returning a bare lambda from an `iftype` branch and assigning a tuple containing a bare lambda to `(((@{(U32): U32} | U32), U32) | String)`.

`ponyc` now rejects bare types as union or intersection types in those type-checking paths.

## Fix `break` and `continue` in a loop's condition

The compiler now checks a `break` or `continue` in a `while` or `repeat` condition as leaving or restarting that loop, the same as one in its body.

At the top level of a method, a `break` or `continue` in a condition failed to compile with "must be in a loop":

```pony
var n: USize = 0
while (if n > 2 then break end; n = n + 1; true) do None end
```

This now compiles, and the `break` leaves the `while`.

Inside another loop, the compiler checked the condition's `break` as if it left the outer loop. A variable that the `break` skipped assigning could then be used after the inner loop or in its `else` clause. That compiled and could crash at run time:

```pony
class H
  var keep: String val = ""

  fun ref g(c: Bool) =>
    var n: USize = 0
    while n < 1 do
      n = n + 1
      var y: String iso = recover String .> append("orig") end
      keep = consume y
      while (if c then break end; y = recover String end; false) do
        None
      end
      y.append("-mutated")
    end
```

This now fails to compile with "can't use a consumed local or field in an expression" at `y.append`, because the `break` can leave before `y` is assigned again.

Assigning a `let` or `embed` field in a loop's condition compiled when the loop wasn't inside another loop's body, and assigned the field on every iteration:

```pony
class C
  let f: USize

  new create(b: Bool) =>
    while (f = 0; b) do None end
```

This now fails to compile with "can't assign to let field 'f' in a loop" ("can't assign to embed field 'f' in a loop" for an `embed` field), as it does in a loop body.

A lambda given as a `break` value in an inner loop's condition couldn't infer its parameter types from the loop's type. Now it can.

A loop's condition also follows the same rule as its body for consumes. You can consume a variable from outside the loop in the condition if you assign it again before the condition ends and before any `break` or `continue`. Before, any such consume was rejected with "can't consume from an outer scope in a loop condition". A consume that isn't restored in time is now reported as "identifier '...' is consumed when the loop exits".

`ponyc` also crashed when a loop could exit with `this` or a field path such as `inner.c` consumed, for example `while true do consume this end` or `inner.c = (consume inner.c; break)` in a loop body. It now reports "identifier 'this' is consumed when the loop exits" or "identifier 'inner.c' is consumed when the loop exits".
## Fix `then` clauses and `dispose()` running the wrong number of times on an error

A `try`'s `then` clause must run exactly once however the `try` ends, and an error in a `with` body must call `dispose()` exactly once. On some error paths the generated code got this wrong:

- An error in a `then` clause, whether the `try` body finished or a `return`, `break` or `continue` left it, went to the same `try`'s `else` clause, so the `then` clause ran twice. Code in the `then` clause could use a value it had already given away.
- A partial call that failed in an `else` clause skipped the `then` clause.
- An error that left several `try`s through their `else` clauses ran only the innermost `then` clause.
- An `error` or a failed `as` in a `with` body called `dispose()` twice.

Now each error runs every `then` clause and `dispose()` it leaves exactly once, and an error in a `then` clause goes to the enclosing `try`.

## Fix a crash on a type alias to an arrow type in a constraint

An arrow type can't be a type parameter's constraint, and `ponyc` rejects one written there. Through a type alias, as in `U: Bx[T]` with `type Bx[X] is box->X`, the arrow got past that check, and `ponyc` crashed when it used the constraint. `ponyc` now rejects it with `constraint contains an arrow type; arrow types can't be used as type constraints`, as it already does for a tuple that reaches a constraint through an alias.

## Fix `consume` and `recover` through a viewpoint

`consume` to a capability, such as `consume val`, and `recover` both checked the wrong capability when a value's type was a viewpoint with a concrete right side. They checked the right side's capability, not the one the viewpoint gives. In a `box` method, a parameter `y: this->A iso` is a `tag`, but `consume val y` and `recover val consume y end` both compiled. A caller could pass a `ref` and get back a `val` that the caller could still change.

`ponyc` now checks against the capability the viewpoint gives. It rejects these with `can't consume to this capability` or `can't recover to this capability`. The same holds for a type parameter on the viewpoint's left, as in `y: X->A iso` with `X: Any #read`.

Before:

```pony
class A

class C
  fun box take(y: this->A iso): A val =>
    consume val y
```

After, consume only to what the viewpoint gives, or take the parameter as an `iso`:

```pony
class A

class C
  fun box take(y: this->A iso): A tag =>
    consume tag y

  fun box take_iso(y: A iso): A val =>
    consume val y
```

## Fix compiler crashes on method chaining with `iso` and `trn` receivers

Two kinds of valid `.>` method chains crashed `ponyc`.

- A chain on an alias of an `iso` or `trn` value, such as `let y = x; y.>f()`, or a chain on the result of another chain, such as `(consume x).>h().>f()`.
- Chaining a `box` method that isn't auto-recovered, because it takes a `ref` argument, on a `trn` receiver, such as `x.>f(r)`, or on an intersection with an `iso` or `trn` member.

These now compile, and the chain's result keeps the receiver's type.

## Fix `iftype` expressions that narrow a type parameter's capabilities

An `iftype` expression whose branches give a value of the narrowed type parameter failed to type-check when you used its result as the type parameter, unless you returned it directly. With `T: Any #any`, `let y: T = iftype T <: Any #read then consume x else consume x end` was rejected with `right side must be a subtype of left side`. So were assignments, arguments and indirect returns of such expressions, and `iftype` conditions with a concrete capability such as `T <: Any box`. These now compile: inside the `iftype`, the narrowed `T` holds the same type argument as `T`.

## Fix reading a field through a `tag` typed as a viewpoint

A `tag` can't be read, but `ponyc` let a program read a field through one when the receiver's type was a viewpoint, such as `box->Z` with `Z` an `iso` type parameter, or `this->Foo iso` in a `box` method. Both are `tag`, so such a method could accept a `tag` to an object that another actor owns and read its fields while that actor writes them. `ponyc` now rejects such a read with `can't read a field through ...`. That includes a receiver typed by an alias to a viewpoint, such as `V[Z]` with `type V[X] is box->X`.

This also rejects reading a field of an `iso` field from a `box` method, which compiled before. The same holds for a field whose type is an `iso` type parameter.

Before:

```pony
class Foo
  var v: U8 = 7

class C
  var f: Foo iso = Foo

  fun box h(): U8 => f.v
```

In a `box` method, `f` is `this->Foo iso`, which is a `tag`. Read it from a `ref` method instead. Callers then need a `ref` receiver:

After:

```pony
class Foo
  var v: U8 = 7

class C
  var f: Foo iso = Foo

  fun ref h(): U8 => f.v
```

## Fix a single `iftype` specialization ignoring its guard

A method with an `iftype` guard and no default method compiled, and calls to it ran the specialization whatever the type argument was:

```pony
class C[A: Any val]
  fun f(): U8 iftype A <: U8 => 1

actor Main
  new create(env: Env) =>
    env.out.print(C[U32].f().string())   // printed 1
```

This now fails to compile with "'f' has an iftype specialization but no default method (without a guard)". Two or more specializations with no default were already rejected.

A specialization whose default comes from a trait also ignored its guard: the class's method replaced the trait's default. It now joins that default, so the trait's method runs when the guard doesn't match:

```pony
trait T
  fun f(): U8 => 0

class C[A: Any val] is T
  fun f(): U8 iftype A <: U8 => 1
```

`C[U8].f()` returns `1`, and `C[U32].f()` now returns `0` instead of `1`.

Some programs that compiled before are now rejected. If a trait's method is abstract and the type writes or inherits only a specialization, `ponyc` reports "no body found for method". If two traits each provide a default and the type adds a specialization, it reports "multiple possible bodies for method". If a type adds a specialization to a plain default from one trait, and another trait in its provides list brings a method group with its own specialization, it reports "provided types have different iftype specializations of method". To fix that, write the default method and every specialization in the type. In the other cases, write a default method in the type.

## Fix false syntax errors in lambdas and partial application

Two kinds of valid program failed with a syntax error that pointed at correct code. A lambda inside an `iftype` body that captured a value whose type parameter had a capability set in its constraint, such as `T: A #share`, failed with `a capability set can only appear in a type constraint`. A partial application of a method whose parameter or return type is a type alias with a capability, such as `this~g()` where `g` takes `x: Id[A] val`, failed with `a type cannot be only a capability`. In both, `ponyc` checked a type it had built itself as if you had written it. Both now compile.

## Fix partial application of methods with `this->` parameter or result types

Partial application of a method whose parameter or result type is a viewpoint of `this`, such as `fun box g(x: this->A box)`, failed when the receiver was a `ref` or a `box`. `c~g()` was rejected with `argument not assignable to parameter`, even though calling `c.g(a)` directly compiled. These now compile. The lambda that the partial application gives has a `ref` apply method if you leave such a parameter unbound, or if a `box` apply method couldn't give the result, as with a `this->A ref` result on a `ref` receiver. Where the viewpoint can't change the type, as with `this->A` when `A` is a `val` type, or with a `val` receiver, it still has a `box` apply method.

## Fix a variable left unassigned by a `break` with a value

A `break` with a value in a loop body leaves the loop without running the rest of the body or the `else` clause. The compiler didn't account for that, so code after the loop could use a variable that the `break` skipped assigning:

```pony
actor Main
  new create(env: Env) =>
    let c = env.args.size() > 0
    var y: String ref
    let r = while true do
      if c then break USize(1) end
      y = String
      break USize(0)
    else
      y = String
      USize(0)
    end
    y.append("boom")
```

This compiled and crashed at run time. It now fails to compile with "can't use an undefined variable in an expression" at `y.append`. The same applies to a variable consumed before the loop that the `break` skipped assigning again, to a field a constructor's loop skipped assigning, and to `repeat` and `for` loops.

## Reject a `for` loop over an iterator with a partial `has_next`

A `for` loop calls its iterator's `has_next()` without `?`. If `has_next` could raise an error, the compiler accepted the loop anyway. An error that `has_next` raised escaped the `for` loop, and no `?` marked where it could happen:

```pony
class Iter
  fun ref has_next(): Bool ? => error
  fun ref next(): U8 => 1

actor Main
  new create(env: Env) =>
    try
      for x in Iter do
        env.out.print(x.string())
      end
    end
```

A `for` loop over `Iter` now fails to compile with "a for loop calls has_next() without a question mark, so has_next can't be partial".

To fix code that hits this, make `has_next` non-partial. If it really can fail, write the loop with `while` and call `has_next()?` yourself:

```pony
let iter = Iter
while iter.has_next()? do
  let x = iter.next()
  // ...
end
```

## Reject a name that differs from `this` only by case

A local, field, parameter, method or package alias whose name differed from `this` only by case, such as `tHis`, could crash the compiler when the same code used `this`:

```pony
actor Main
  new create(env: Env) =>
    let tHis: U8 = 0
    this.foo()
  fun foo() => None
```

Pony already rejects two names that differ only by case. A name like `tHis` now gets the same treatment against `this`: it fails to compile with "can't use the name 'tHis', which differs from 'this' only by case". Rename it to fix code that hits this.

## Reject `?` on a call to a behaviour or actor constructor

A behaviour or an actor constructor can't be partial, because the caller doesn't wait for it to finish. The compiler still accepted `?` on calls to them:

```pony
actor A
  be f() => None

actor Main
  new create(env: Env) =>
    let a = A.create()?
    a.f()?
```

These calls now fail to compile with "call is partial but the method is not - this question mark should be removed", the same error a call to a function that can't raise an error gets. To fix code that hits this, remove the `?`.

## Fix building ponyc with GCC on Alpine Linux

A release build of ponyc with GCC failed on Alpine Linux with a `-Werror=nonnull` error in `src/libponyc/ast/lexer.c`. The build now succeeds.

## Link `pony-dep` on Windows against a supported LibreSSL

`pony-dep` uses LibreSSL for its HTTPS downloads. The Windows builds of `pony-dep` linked LibreSSL 3.9.1, a release that no longer gets security fixes. They now link LibreSSL 4.3.5.

## Fix a compiler crash on `addressof` through `this` in a `box` method

Taking the address of a method on `this`, or on a field read through `this`, inside a `box` method crashed the compiler:

```pony
use @register[None](self: C box, cb: Pointer[None])

class C
  fun apply(value: I32): I32 => value * 2

  fun setup() =>
    @register(this, addressof this.apply)
```

This now compiles.

An FFI parameter can also name the receiver's type, as in `@{(C box, I32): I32}`. In a `box` method of a class, actor, struct or trait, `this` and a `ref` field that you read from it can be `ref`, `val` or `box`, depending on the object, so they don't fit a parameter that names a `box` receiver. Assign the receiver to a local of the type that the error message gives, here `C box`, and take the address through the local:

```pony
use @register_fixed[None](self: C box, cb: @{(C box, I32): I32})

class C
  fun apply(value: I32): I32 => value * 2

  fun setup() =>
    let self: C box = this
    @register_fixed(self, addressof self.apply)
```

## Reject type parameters that shadow visible types by case or when unused

Previously, `ponyc` accepted a type parameter whose name differed only by case from a `builtin` type, an unaliased imported type, or a type declared later in the same package. It also accepted an unused type parameter with an explicit constraint (such as `class D[String: Any val]`) even when its name matched a visible type exactly or differed only by case. `ponyc` now rejects all of these with `type parameter shadows existing type`. Rename the type parameter so it does not match any visible type regardless of case.

Before:

```pony
class C[StrinG]
  fun f(x: StrinG): StrinG => x

class D[String: Any val]
```

After:

```pony
class C[T]
  fun f(x: T): T => x

class D[T: Any val]
```

## Fix mixed-case FFI calls breaking later case-differing FFI calls

Calling an FFI function whose name contains uppercase letters no longer causes a later call to a lowercase FFI function with the same letters (such as `@Foo()` followed by `@foo()`) to fail with `An FFI call needs a declaration`.

FFI names now resolve by exact case in any call order: calling an undeclared or ambiguous FFI function no longer breaks calls to another FFI function whose name differs only by case, and calling a declared lowercase FFI function first no longer causes repeated errors on later calls to an ambiguous spelling.

## Fix compiler crashes and dropped methods on inherited trait method clashes

Inheriting a trait method whose name differs only by case from a `let` or `var` field, or matches or differs only by case from a file-level `use` package alias, now reports a compile error instead of crashing the compiler with an assertion failure.

Inheriting an `iftype`-specialized trait method group whose name clashes with a field, case-differing member, or file-level `use` package alias now reports the clash error directly instead of silently dropping the method group. Inheriting a trait behaviour as part of an `iftype`-specialized method group on a `class`, `primitive`, or `struct` now reports a compile error instead of accepting the behaviour on the non-actor type.

## Reject primitives that clash with synthesized eq or ne

When a `primitive` does not declare or inherit `eq` or `ne`, the compiler synthesizes them. Previously, a `primitive` with a case-differing method (`eQ`, `nE`) or a conflicting file-level `use` alias (`use eq = ...`, `use eQ = ...`) compiled with broken or missing synthesized equality methods, and a `primitive` method parameter or local named `eq` or `ne` (or differing only by case) shadowed the synthesized method without error.

The compiler now rejects these clashes with a `can't reuse name` error, just as it does for explicit `eq` and `ne` methods. This also applies to object literals and lambdas that become primitives (no fields or captures, no behaviours, and no mutating capability).

If existing code defines a conflicting method, alias, parameter, or local on a `primitive`, rename the conflicting declaration:

```pony
// Before (compiled previously, now rejected)
primitive P
  fun eQ(that: P): Bool => false

// After
primitive P
  fun matches(that: P): Bool => false
```

## Check the receiver's capability when taking a method's address

`addressof` on a method didn't check that the receiver could call that method. A `ref` method's address could be taken through a `val` or `box` receiver and passed to C, which could then call it and change an object that Pony treats as immutable:

```pony
use @foo[None](p: Pointer[None])

class C
  var y: I32 = 0
  fun ref bump() => y = y + 1

actor Main
  new create(env: Env) =>
    let c: C val = recover val C end
    @foo(addressof c.bump)
```

This now fails to compile with "receiver type is not a subtype of target type". `addressof` now checks the receiver as a call `c.bump()` does. Because C can pass any argument values and keeps the result, an `iso` or `trn` receiver is accepted only when the method's parameter and result types allow it. Take the address through a receiver that could make the call:

```pony
    let c: C ref = C
    @foo(addressof c.bump)
```

The same check applies to `this` in a constructor before every field has a value, as it does for a call. Give the fields their values first, or give them default values.

## Fix actors left unrun in programs that use pinned actors

After a scheduler thread handed a pinned actor to the pinned actor thread, it could stop checking its own run queue while an actor was still on it. That actor's waiting messages then didn't run: the program could finish without running them, or, in a program that kept running, they could wait for a long time. It depended on thread timing, so it was rare. Scheduler threads now check their own run queue before they look for work elsewhere.

## Fix variable state in a try's else and then clauses

The compiler now decides the state of each variable in a `try` expression's `else` clause, in its `then` clause, and after the `try` from the paths that reach each point. Before, it built that state mostly from the end of the body, so some unsafe programs compiled and some safe ones were rejected.

The `else` clause runs when an error point in the body raises an error. It now sees each variable as it is at those error points. A consume on a branch that leaves the body by `error` now reaches the `else` clause. Before, this compiled and changed a `val` string through the `iso` reference that had been consumed to make it:

```pony
actor Main
  new create(env: Env) =>
    let x: String iso = recover String .> append("orig") end
    var keep: String val = ""
    try
      if env.args.size() < 100 then
        keep = consume x
        error
      end
    else
      x.append("-mutated")
    end
    env.out.print("keep=" + keep)
```

It now fails with "can't use a consumed local or field in an expression" at `x.append`. The same is true for the `then` clause, which also runs when a `return`, `break` or `continue` leaves the body or the `else` clause. A consume before such a jump now reaches the `then` clause. With `break` and a variable declared inside the loop, the old behaviour could crash the program.

A variable that the body assigns before every error point is now assigned in the `else` clause. This now compiles:

```pony
primitive P
  fun f(c: Bool) ? => if c then error end

actor Main
  new create(env: Env) =>
    var y: String
    try
      y = "a"
      P.f(env.args.size() < 100)?
    else
      env.out.print("else " + y)
    end
    env.out.print(y)
```

A `break` or `continue` that leaves a `try` runs its `then` clause on the way out. The state on that path now includes what the `then` clause does. If the clause consumes a field, `this`, or a local, a parameter or a `match` capture from outside the loop, the compiler now reports "identifier 'y' is consumed when the loop exits" at the jump, with an Info line at the consume in the clause. Before, a program that consumed a local, a parameter, a `match` capture or a field there compiled, and code after the loop could use the consumed value. An assignment in the `then` clause now counts on the path of a `break` in a loop's condition or a `break` with a value, and on the path of a `return` from a constructor. The compiler checks that every field is defined after the last `then` clause the `return` runs, so this now compiles:

```pony
class C
  var a: U8
  new create(c: Bool) =>
    try
      if c then return end
      a = 1
    then
      a = 2
    end
```

A `break` or `continue` in a loop's `else` clause targets the enclosing loop. If a `try ... then` or a `with` block sat between the two loops, the compiled program skipped the `then` clause or the `dispose()` call. It now runs them, and a consume before such a `break` or `continue` reaches those `then` clauses.

A variable that the body consumed can now be assigned again in the `else` clause, the body, or the `then` clause:

```pony
actor Main
  var keep: String val = ""
  new create(env: Env) =>
    let a: Array[U8] = [1]
    var x: String iso = recover String end
    try
      keep = consume x
      a(0)?
      x = recover String end
    else
      x = recover String end
    end
    x.append("ok")
```

The new rules reject some programs that compiled before:

- a use in the `else` or `then` clause of a variable consumed on a path that reaches the clause, as in the first example
- a `then` clause that consumes a variable from outside a loop, when a `break` or `continue` runs the clause
- a `let` or `embed` field assigned before an error point and assigned again in the `else` clause

This change doesn't fix a related problem with named arguments. The compiler checks them in the order they are written, but the program evaluates them in the order of the method's parameters, so a use and a consume in named arguments can still be checked in the wrong order.

## Spread work across scheduler threads faster

When a scheduler thread runs out of work, it now takes several actors at once from another thread instead of one. This makes some programs that keep many actors busy across threads run faster: in our benchmarks, throughput rose by up to 2.1 times. Programs that rarely need to move work between threads run about the same.

## Debian 13 added as a supported platform

We've added arm64 and amd64 builds for Debian 13. We'll keep building ponyc releases for Debian 13 until two newer Debian releases have shipped.

## Fix a `break` or `continue` in a `then` clause that a jump runs

A `return` inside a loop in a `try`'s body or `else` clause runs the `try`'s `then` clause on the way out. If that `then` clause had its own `break` or `continue`, the compiled code sent it to the loop around the `return`, not the loop around the `try`. The `then` clause could then run more than once:

```pony
class R
  let log: Array[String] = Array[String]

  fun ref f(n: USize) =>
    var outer: USize = 0
    while outer < 3 do
      outer = outer + 1
      try
        while true do
          if n < 100 then return end
        end
      then
        log.push("then")
        if outer < 100 then break end
      end
      log.push("after")
    end
    log.push("fell")
```

`R.f(0)` logged `then`, `then` and `fell`. A `break` or `continue` in a `then` clause now targets the loop around the `try`, as it does when the `then` clause runs on the normal path, and it takes the place of the `return`. `R.f(0)` now logs `then` and `fell`.

## Reject `?` on a partial application

A `?` after a partial application was accepted:

```pony
class C
  fun h(x: U8) => None

actor Main
  new create(env: Env) =>
    let c: C ref = C
    let k = c~h()?
```

Forming a partial application doesn't call the method, so it can't raise an error, and the `?` marked nothing. It now fails to compile with "a partial application can't raise an error, so it can't be marked with '?'; remove it". This applies to functions, behaviours, constructors and bare methods, whether or not the method is partial.

To fix code that hits this, remove the `?`. If the method is partial, the partial application's result is partial, so mark the calls to it instead:

```pony
class C
  fun p(x: U8): U8 ? =>
    if x == 0 then error end
    x

actor Main
  new create(env: Env) =>
    let c: C ref = C
    let k = c~p()
    try k(1)? end
```

## Fix iftype conditions in an object literal or lambda in a trait's default method

In a trait's default method, an `iftype` inside an object literal or lambda didn't compile when its subject named both a type parameter from outside the literal and one declared in it, such as `iftype (A, X) <: (Stringable val, Stringable val)`. A release build of ponyc rejected it with errors such as "can't find definition of 'A'", and a debug build crashed. An `iftype` guard on a method of such a literal was rejected with "the subtype in an iftype guard must be a type parameter or a tuple of type parameters". Both now compile and narrow as they do in an object literal in a class's method:

```pony
trait T[A: Any val]
  fun f(a: A): String =>
    let o = object
      fun k[X: Any val](x: X): String =>
        iftype (A, X) <: (Stringable val, Stringable val) then
          a.string() + " " + x.string()
        else
          "no"
        end
    end
    o.k[U8](1)
```

An `iftype` condition or an `iftype` guard on a method whose subject is a tuple inside a tuple, such as `iftype ((A, B), C) <: ...`, crashed ponyc. ponyc now reports "the subtype in an iftype condition must be a type parameter or a tuple of type parameters", or the same with "guard" for a guard.

## Fix a compiler crash when a lambda or array literal's expected type is an unconstrained type parameter

When an untyped lambda, an array literal, or an array literal's `values()` had an unconstrained type parameter as its expected type, the compiler crashed or hung. That includes a variable's type, a parameter's type, and a type parameter it was to infer:

```pony
class C[X]
  fun f() =>
    let a: X = [1; 2]
```

The compiler now reports an error instead. An unconstrained type parameter gives the literal no type to infer its elements or parameters from, so this example fails with "could not infer literal type, no valid types found".

## Fix capturing a non-sendable variable from outside a `recover` block

Inside a `recover` block, a lambda that captured a non-sendable variable from outside the block by name, or used it implicitly, failed to compile, and so did an object literal that used it:

```pony
class C
  fun tag id(): U8 => 1

actor Main
  new create(env: Env) =>
    let x: C ref = C
    let f: {(): U8} val = recover val
      {()(x): U8 => x.id()} val
    end
```

This was rejected, with "this parameter must be sendable (iso, val or tag)" or "argument not assignable to parameter", while capturing `x = x` compiled. Inside a `recover`, a non-sendable variable from outside it is read as a `tag`, and these captures now get that `tag` type too. The lambda can call `tag` methods on it, as in the example.

## Sanitizers now check the Pony runtime in compiled programs

ponyc merges its runtime into every program it compiles. In a ponyc built with `address_sanitizer`, `thread_sanitizer`, or `undefined_behavior_sanitizer`, that runtime was built without the sanitizers, so the sanitizers checked none of the runtime's code in those programs. ThreadSanitizer also had no record of the runtime's synchronization, so it reported false data races in Pony programs.

The runtime that a sanitizer build of ponyc merges into programs is now built with the same sanitizers as ponyc. The sanitizers now check the runtime's code in your programs, and those programs run slower than before. ThreadSanitizer no longer reports the false data races.

## Align object literal field initialiser and lambda capture scoping with classes

Field initialisers in object literals and capture values in lambdas now follow the same scoping rules as field initialisers in classes.

Each field initialiser in an object literal, and each capture value in a lambda, can now read earlier fields or captures declared in the same literal. Earlier `var` fields and earlier captures can be reassigned in later initialisers or capture values, without affecting same-named variables in the enclosing scope.

```pony
// Earlier fields and captures are now in scope for later ones.
let o = object
  let a: U32 = 10
  let b: U32 = a + 5
  fun get(): U32 => a + b
end

let f = {()(a: U32 = 10, b: U32 = a + 5): U32 => a + b}
```

A local variable declared inside a field initialiser or capture value is now isolated from the enclosing method and type, so it can shadow names from the enclosing scope without causing a reuse error.

A local variable declared inside a field initialiser or capture value can no longer share a name (ignoring case) with any member of the literal itself. Members include declared fields, explicit or implicit captures, declared or inherited methods, the default `create` constructor, and a lambda's `apply` (or custom method name). When a literal becomes a primitive (no declared fields other than `_`, no explicit or implicit captures other than `_`, no behaviours, and no `ref`, `iso`, or `trn` capability), its members also include `eq` and `ne`.

Because earlier fields and captures now shadow same-named outer variables in later field initialisers and capture values, a later field initialiser or capture value that reads or reassigns a shadowed name now refers to the earlier field or capture instead of the outer variable. Existing code that relied on the outer variable can now fail to compile (for example, consuming an earlier field or capture) or silently read or mutate the earlier field or capture instead. In an object literal that isn't an actor, and in a lambda, taking `addressof` an earlier `var` field or capture is also rejected (unlike class field initialisers) because the anonymous object is not allocated until all initialisers finish. Use a distinct name when a later initialiser or capture value needs to refer to an outer variable. In an object literal that isn't an actor, or a lambda, you can also use `this.<field>` to refer to a shadowed field of the enclosing type.

```pony
// Before: `consume x` consumed the outer `x` and left capture `x` intact.
// Now: `consume x` refers to the earlier capture `x` and fails to compile.
let x: C ref = C
let f = {()(x, y: C ref = consume x) => None}

// After: give the earlier capture a different name.
let x: C ref = C
let f = {()(saved: C ref = x, y: C ref = consume x) => None}

// Before: `y` read the outer `n` (1).
// Now: `y` reads the earlier field `n` (2).
let n: U8 = 1
let o = object
  let n: U8 = 2
  let y: U8 = n
end

// After: give the outer variable or field a distinct name (or use `this.<field>` for an enclosing field).
let outer_n: U8 = 1
let o = object
  let n: U8 = 2
  let y: U8 = outer_n
end
```

Rename any local variable declared inside a field initialiser or capture value that shares a name (ignoring case) with a member of the literal.

```pony
// Before: compiled. Now: can't reuse name 'foo'.
let o = object
  let a: U8 = (let foo: U8 = 1; foo)
  fun foo(): U8 => a
end

// After: rename the local inside the initialiser.
let o = object
  let a: U8 = (let tmp: U8 = 1; tmp)
  fun foo(): U8 => a
end
```

## Fix an `iftype` in an inherited default argument always taking its `then` branch

When a trait or interface method's default argument has an `iftype` on one of the method's own type parameters, such as `y: U8 = iftype X <: Bar then 10 else 30 end`, calls to the method on a type that inherits it took the `then` branch for every type argument. If the `then` branch used the narrowed type, ponyc crashed instead. Each call now takes the branch its type argument selects, as it does for a method written in the type itself:

```pony
trait val Bar

trait T
  fun f[X: Any val](x: X, y: U8 = iftype X <: Bar then 10 else 30 end): U8 =>
    y

primitive E is T

actor Main
  new create(env: Env) =>
    env.out.print(E.f[U8](1).string()) // prints 30; it used to print 10
```

## Fix `this->` types in a primitive's `box` method

In a primitive's `box` methods (including a plain `fun`) and constructors, the compiler treated `this->` as if `this` could be `ref`. A primitive is never `ref`, so the compiler rejected valid code, such as aliasing a `this->A` value:

```pony
primitive P
  fun box ret_ok[A: Any #any](x: this->A): this->A =>
    let y: this->A = x
    y
```

The compiler reported `right side must be a subtype of left side`. In those methods and constructors, the compiler now treats `this` in `this->` as only `val` or `box`, and the example compiles. A trait's default method is still checked in the trait, where `this` can be `ref`, even when only primitives provide the trait. When the compiler compares two method signatures, for example to check that a primitive provides an interface, it still treats `this` as possibly `ref`.

## Fix a hang at exit when a pinned actor receives an I/O event during shutdown

A program could hang at exit when an I/O event, such as a signal, reached one of its pinned actors as the program was exiting. One thread spun at full CPU and the process never ended. Programs built with a debug runtime failed an assertion instead.

Such a program now exits. The pinned actor does not run the behaviour for an event that arrives as the program exits.

## Fix macOS programs killed when they start a process while they make their first request for random bytes

On macOS, the kernel could kill a Pony program with SIGKILL when one actor started a process with `StartProcess` at the same moment another actor made the program's first request for random bytes, for example through `RandBytes` or TLS. The runtime now sets up the system's random number generator when the program starts, before it starts any thread, so starting a process can no longer race with that first request.

## Name the type parameter in a capability error

When a value of a type parameter's type had the wrong capability, the compiler's explanation named the type parameter's constraint instead of the type parameter. For example:

```pony
class C[T: Any #read]
  var g: T
  new create(g': T) => g = g'
  fun q(o: C[T] box): T => o.g
```

The explanation said `Any box is not a subtype of T ref: the type parameter has no lower bounds` and pointed at the constraint. It now says `T box is not a subtype of T ref: when the type argument is ref, box is not a subcap of ref`.

When a type parameter value is assigned where an ephemeral one is needed, such as an `iso` field, the explanation now also suggests consuming the variable, as it already did for other types.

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

## Fix garbage collection that never finished on a reference cycle through memory Pony didn't allocate

When a reference cycle ran through memory that Pony didn't allocate, garbage collection never finished and the program hung. For example, a `struct` whose memory came from C over FFI, with a field that pointed back at the same struct, made the next garbage collection of an actor that held it hang. Sending such a struct in a message hung in the same way. Both now finish.

## Add the capability sets `#send*` and `#any*`

A type parameter constraint can now have the capability `#send*` or `#any*`. `#send*` is `#send` and `iso^`. `#any*` is `#any`, `iso^` and `trn^`. With them, you can write generic code for ephemeral values, such as the `String iso^` that an iterator makes:

```pony
interface Producer[A: Any #any*]
  fun ref next(): A ?

primitive Collect
  fun apply[A: Any #any*](from: Producer[A]): Array[A!] =>
    let all = Array[A!]
    try
      while true do
        let item: A! = from.next()?
        all.push(consume item)
      end
    end
    all
```

`Collect[String iso^](strings)` gives you an `Array[String iso]`.

A value of type `A` can be ephemeral here, so a variable, a field, a parameter or a pattern can't have the type `A`. Use `A!`, which is a `String iso` when `A` is a `String iso^`. A method can return an `A`. If you consume an `A!`, the result has a type that you can only write with a type alias. With `type Moved[A: Any #any*] is A^`, it's `Moved[A!]`.

You can use `A` as a type argument only for a type parameter that allows every capability that `A` can have. `Array[A]` is an error, and `Array[A!]` isn't.

An `iftype` expression can have the new sets on its right side, as in `iftype A <: Any #send* then`. If no capability that the condition leaves can be ephemeral, as in `iftype A <: Any val then` or `iftype A <: Any #share then`, a variable can have the type `A` in that branch. After `iftype A <: Any iso then`, `A` can still be an `iso^`. A condition on `A!` or `A^` doesn't change what `A` can be in the branch.

There can't be a space before the `*`.

## Fix `iftype` results for methods with an `iso^` or `trn^` type argument

If a program used the same generic method with a type argument such as `String iso` and with `String iso^`, both calls ran the same code, and `iftype` gave the same result in both:

```pony
primitive P
  fun is_ephemeral[A: String #any](): Bool =>
    iftype A <: String iso^ then true else false end
```

`P.is_ephemeral[String iso]()` and `P.is_ephemeral[String iso^]()` were both `true` or both `false`. The one that the compiler reached first decided which. Now the first is `false` and the second is `true`. This is only for the type parameters of a method. An `iftype` on a type parameter of a class still gives one result for both, unless the constraint has `#send*` or `#any*`.

## Fix `F64.i128()` and `F64.u128()` for NaN on 32-bit and Windows targets

On 32-bit targets and on Windows, converting a NaN to `I128` or `U128` with `F64.i128()` or `F64.u128()` could return a non-zero value, such as `I128.min_value()`, depending on the NaN's bits. These conversions now return 0 for every NaN, as they already did on other targets.

## Fix a guard's narrowing not reaching an `iftype`, object literal, or lambda in a default argument

A guarded method's default arguments are used only where its `iftype` guard holds. A plain default could already use the guard's narrowing: under `iftype A <: Bar`, a default of `NeedBar[A].size()` compiled. An `iftype`, object literal, or lambda in a default could not, so programs like this one were rejected with "type argument is outside its constraint":

```pony
trait val Bar

class NeedBar[T: Bar val]
  new create() => None
  fun size(): USize => 1

class C[A: Any val]
  fun f(x: {(): USize} val = {(): USize => NeedBar[A].size()}): USize
    iftype A <: Bar
  =>
    x()
  fun f(x: {(): USize} val = {(): USize => 0}): USize => 100
```

These programs now compile. The guard's narrowing applies in the guarded method's defaults as it does in its body. So an `iftype` in a default whose capability conflicts with the guard's is now an error, as it is in the body. This program is now rejected with "type parameter constraint has no valid capability":

```pony
trait val Bar
trait Qux

class D[A: Any #read]
  fun g(y: U8 = iftype A <: Qux ref then 1 else 2 end): U8
    iftype A <: Bar val
  =>
    y
  fun g(y: U8 = 2): U8 => y
```

Under the guard, `A` is a `val`, so it is never a `Qux ref`, and the `iftype` always gives its `else` value. Use that value as the default:

```pony
  fun g(y: U8 = 2): U8
    iftype A <: Bar val
  =>
    y
```

## Fix crashes on a type parameter default that names its own type

A type alias whose type parameter default names the alias itself crashed the compiler, even when the default is valid. For example, this alias, where `G` stands for `G[G[U8]]`, which is `U8`, now compiles:

```pony
type G[X = G[U8]] is X
```

A default that can only be resolved by using itself, directly or through another type's default, now gets the error "default type argument for 'X' depends on itself" at the definition, whether or not anything uses the type. Before, such a definition crashed the compiler (`type G[X = G] is X`), reported a confusing "type argument is outside its constraint" error where it was used (`class C[X = C]`), or was accepted when nothing used it.

## Fix the recursive type alias check

The check that decides whether a recursive type alias is valid rejected some valid aliases, accepted some invalid ones, and let several shapes through that then crashed or hung the compiler. It now checks each recursive alias as if every helper alias it uses were written out in full, so factoring part of an alias into a helper alias no longer changes whether it compiles.

These aliases are valid and now compile. Before, they were rejected with "can't be infinitely recursive":

```pony
type W[X] is (X | U32)
type G[X] is Array[W[X]]
type T is (None | G[T])        // T is (None | Array[(T | U32)])

type R[X, Y] is (None | X | Array[R[Y, X]])
type T2 is R[U32, T2]

type Phantom[X] is U32
type T3 is (Phantom[T3] | Array[T3])   // T3 is (U32 | Array[T3])
```

A recursive alias needs a base case: a union with a member that depends on the alias and a member that doesn't. These aliases have none, and they are now errors. Before, they were accepted:

```pony
type W[X] is (X | Array[X])
type Bad1 is Array[W[Bad1]]           // Array[(Bad1 | Array[Bad1])]

type Drop[X, Y] is Array[X]
type Bad2 is Drop[Bad2, (None | U32)] // Array[Bad2]

type Bad3 is (Array[Bad3], (U8 | None))

type G[X] is Array[(X | Array[X])]
type Bad4 is G[Bad4]                  // Array[(Bad4 | Array[Bad4])]
```

To fix one, add a non-recursive alternative where the recursion happens, for example `type Ok is (None | Array[W[Ok]])` instead of `Bad1`.

This alias crashed the compiler. It now gets the "can't be infinitely recursive" error:

```pony
type Wrap[X] is (X | U32)
type F[X] is Wrap[Wrap[X]]
type Bad5 is F[Bad5]                  // ((Bad5 | U32) | U32)
```

A recursive alias whose type arguments grow at each level of the recursion is now an error at its declaration:

```pony
type L[X] is (None | X | Array[L[Array[X]]])
```

`L[U8]` contains `L[Array[U8]]`, which contains `L[Array[Array[U8]]]`, without end. Before, the declaration was accepted, and a program that used `L` either failed during reachability analysis after tens of seconds with "reached the maximum type instantiation depth of 128 during reachability analysis", or kept running in reachability analysis without finishing. The error now points at the type argument that grows and names its type parameter. These type arguments don't grow and are fine: the type parameter itself, with or without a capability or `^`/`!`; a renaming alias of it such as `Id[X]` with `type Id[X] is X`, written without a capability or `^`/`!`; a type that doesn't contain a type parameter; and a larger type that feeds a different type parameter and never comes back, as in `type P[X, Y] is (None | Array[P[X, Array[X]]])`.

A recursive alias that passes a renaming alias of its type parameter to itself also compiles now. Before, a use of `type Id[X] is X` with `type L[X] is (None | Array[Id[L[Id[X]]]])` failed with "type argument is outside its constraint".

## Fix exponential compile time for a type parameter constrained by a nested generic type alias

Compiling a type parameter whose constraint is a deeply nested generic type alias took time that doubled with each level of nesting. In this example, each alias refers to two aliases of the level below:

```pony
type A0[X] is (Array[X] | None)
type B0[X] is (None | Array[X])
type A1[X] is (A0[X] | B0[X])
type B1[X] is (B0[X] | A0[X])
// A2 and B2 through A20 and B20 continue the same way

class C[T, U: A20[T]]
  fun f(u: U): U => u
```

The compile time no longer doubles with each level.

## Fix a crash when a `try ... then` without `else` is used as a value

A `try` with a `then` clause and no `else` clause, used as a value, could crash ponyc while it generated code. For example:

```pony
trait T
  fun name(): String

class C is T
  fun name(): String => "C"

actor Main
  new create(env: Env) =>
    let x: (T | None) = try C then env.out.print("then") end
    match x
    | let t: T => env.out.print(t.name())
    end
```

This program now compiles and prints `then` and then `C`.

## Fix misleading errors for an `iftype` subject that isn't a type parameter

The subject of an `iftype` condition or method guard must be a type parameter or a tuple of type parameters. When it wasn't, ponyc's error depended on how the subject was written:

- In a method body or guard, a subject that named a type from another package, such as the builtin `U8`, or some types from the same package, such as one declared later in the same file, got "can't find definition of ...". So did a misspelled type parameter.
- A guard whose subject named a value or a type got the message for an `iftype` condition.
- A tuple subject that named the same type parameter twice, such as `iftype (A, A) <: (Bar, Bar)`, got "can't reuse name 'A'", pointing at the type parameter's declaration.
- In an `or` guard, where each branch must name the same single type parameter, a tuple subject got "must be a type parameter or a tuple of type parameters", and a builtin type or a value in a later branch got "all branches of an 'or' guard must constrain the same type parameter".

Now ponyc reports each of these at the subject: "the subtype in an iftype condition must be a type parameter or a tuple of type parameters", or the same with "guard" for a method guard. A repeated type parameter gets "the subtype in an iftype condition names the type parameter 'A' more than once", or the same with "guard" for a method guard. Any subject in an `or` guard that isn't a single type parameter gets "the subtype in each branch of an iftype 'or' guard must be a single type parameter".

## Fix runtime functions not inlining into Pony programs on OpenBSD

ponyc merges the runtime into each program so that it can inline runtime functions, such as object allocation and the garbage collector's poll, into your code. On OpenBSD, runtime functions were not inlined into your code, so programs made a function call each time they allocated an object or polled the garbage collector. Runtime functions now inline into Pony code on OpenBSD as they do on other platforms.

## Apply `!` and `^` on a tuple type alias to each element

A `!` or `^` on a type alias had no effect on a tuple written in the alias's body, including a tuple inside a union or intersection. For example, with `type IsoPair is (String iso, U8)`, `IsoPair!` stayed `(String iso, U8 val)`, and aliasing an `IsoPair` value as `IsoPair!` was rejected. The modifier now applies to each element of the tuple, the same as aliasing or consuming a value of the element's type: `IsoPair!` is `(String iso!, U8 val)` and `IsoPair^` is `(String iso^, U8 val^)`. An element that already has a `!` or `^` combines with the modifier: with `type E is (String iso^, U8)`, `E!` is `(String iso, U8 val)`.

```pony
type IsoPair is (String iso, U8)

primitive P
  fun f(x: IsoPair) =>
    let a: IsoPair! = x
```

Code that relied on the modifier being dropped can now fail to compile. For example, consuming an `IsoPair!` to return an `IsoPair^` is now rejected, because an aliased `String iso!` can't become a `String iso^`. Use `IsoPair` where the code needs to keep the `iso` element.

```pony
// Now rejected
fun f(x: IsoPair!): IsoPair^ => consume x

// Use this instead
fun f(x: IsoPair): IsoPair^ => consume x
```

## Fix type aliases on either side of a viewpoint arrow

A type alias whose body is a type parameter was rejected on the left side of a viewpoint arrow with "only 'this', refcaps, and type parameters can be viewpoints". Pony now accepts such an alias there. `Id[A]->Foo ref` means the same as `A->Foo ref`:

```pony
type Id[T] is T

class Foo
  fun f[A: Foo #read](x: Id[A]->Foo ref): A->Foo ref => x
```

A type alias on the right side of a viewpoint arrow wasn't checked against its constraints, so code with a type argument outside the alias's constraint compiled. Pony now checks type arguments against their constraints on both sides of a viewpoint arrow, as it does everywhere else, and that code no longer compiles:

```pony
type C[T: Foo val] is T

class Foo
  fun f(x: box->C[Foo ref]) => None  // error: type argument is outside its constraint
```

## Fix `embed` fields whose type is a type alias

An `embed` field whose type was a type alias didn't get the same checks and finalisation as a field that names the type directly. A field that embedded its own class through an alias wasn't rejected as recursive, and the compiler crashed. A field whose alias gives a `tag` type, such as `type TagC is C tag`, wasn't rejected as `tag`. An embedded object's `_final` never ran when the enclosing class or actor had no `_final` of its own. All three now behave the same as without the alias:

```pony
type SelfAlias is Node

class Node
  embed next: SelfAlias = Node  // error: embedded fields can't be recursive
  new create() => None
```

## Fix a crash when an earlier `iftype` specialization in a subtype runs in place of the supertype's specialization

A call runs the first `iftype` specialization whose guard holds. A subtype could put a specialization before the one that corresponds to a supertype's specialization, with a signature that the supertype's specialization doesn't allow. A call through the supertype then ran the earlier specialization, and `ponyc` crashed while generating code:

```pony
trait val T
  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8
  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String)

primitive C is T
  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String) iftype N <: U16 => "oops"
  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8 => 42
  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String) => 0

actor Main
  new create(env: Env) =>
    let t: T = C
    env.out.print(t.f[U8, U16](1, 2).string())
```

For the call to `f[U8, U16]` through `T`, `ponyc` types the result as `U8` from `T`'s `M <: U8` specialization. The call runs `C`'s `N <: U16` specialization, which returns a `String`.

`ponyc` now rejects `C is T`: "this method 'f' isn't a subtype of the supertype's method below, and ponyc can't show that the two are never chosen for the same types". The same applies to any signature the override rules reject, such as one that is partial where the supertype's specialization isn't, or that isn't `\noalloc\` where the supertype's specialization is. A program that never called `f` through `T` compiled before, and `ponyc` now rejects it too. When the supertype is an interface that the type doesn't name in its provides list, the type is no longer a subtype of that interface, so a `match` or an `iftype` against the interface no longer treats the type as one.

`ponyc` accepts an earlier specialization when its signature satisfies the supertype's specialization. It also accepts one when no type satisfies its guard and the guard of the supertype's specialization together, or when an earlier guard of the type or of the supertype holds for every type that satisfies both guards. A subtype passes this way, for example, when it keeps the supertype's order or adds an `and` clause to one of the supertype's guards. To fix a rejected type, give the earlier specialization a compatible signature:

```pony
primitive C is T
  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype N <: U16 => 1
  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8 => 42
  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String) => 0
```

Or move it after the specialization that corresponds to the supertype's. A type that writes one specialization and inherits the others gets its own specialization ahead of the inherited ones, unless its guard holds for the same types as the guard of an inherited one, so write the whole group in the order you need.

## Combine a bare `!` or `^` on a type alias with the modifier in its body

A `!` or `^` written on a type alias without a capability replaced a `!` or `^` written in the alias's body. With `type S is String iso^`, `S!` was `String iso!`, while aliasing a `String iso^` value gives a `String iso`. A bare `!` or `^` on a type alias now applies to the alias's expansion as a whole, the same as aliasing or consuming a value of that type does: `S!` is `String iso`, and with `type A is String iso!`, `A^` is `String iso!`.

Code that relied on the old types can fail to compile:

```pony
type S is String iso^

primitive P
  // Compiled before, because S! was String iso!. Now rejected, because S! is
  // String iso and a String tag isn't one.
  fun f(x: String tag): S! => x
```

The same applies to an alias reference with a bare `!` or `^` inside another alias's body, when a capability reaches it. With `type W is (S! | Array[U8] iso)`, `W iso` was `(String iso! | Array[U8] iso)`, and is now `(String iso | Array[U8] iso)`.

A `!` or `^` written together with a capability still replaces the modifier in the body, so `S iso!` is `String iso!`. Where the alias's body has a single capability, write it with the modifier to keep the old type; otherwise, write the type out.

## Fix a crash when a call is typed from an `iftype` specialization that doesn't run

`ponyc` types a call to a method with `iftype` specializations from the specialization the call selects. When `ponyc` couldn't yet evaluate a guard, it either skipped the guard or evaluated it with the wrong types, and typed the call from a later specialization, though the earlier one could run. That happened for a guard on one of the method's own type parameters, for a type argument that contains a type parameter, such as `Array[T] val`, and for a guard that mentions `this`. The program then crashed while generating code:

```pony
class C[A: Any val]
  new create() => None
  fun f[M: Any val](): String iftype M <: U8 => "first"
  fun f[M: Any val](): U8 iftype A <: U8 => 2
  fun f[M: Any val](): (U8 | String) => 0

actor Main
  new create(env: Env) =>
    let x: U8 = C[U8].f[U8]()
    env.out.print(x.string())
```

`ponyc` typed `C[U8].f[U8]()` as `U8` from the second specialization, but the call runs the first one, which returns a `String`.

Now a guard that still names a type parameter, or that mentions `this`, counts as undecided when the call is typed. `ponyc` stops at the first undecided guard and types the call with the default method's signature, which every specialization's signature satisfies. The example above now fails to compile, because the call can return a `String`. A guard whose types are all known is now decided even when other type arguments of the call aren't, so some calls in generic code get the narrower type of the specialization they select.

A guard that tests only a capability against a type with no members, such as `A <: Any val`, is decided when the subject's own capability is known: `Array.clone` on an `Array[Array[T] val]` is still typed `iso^`.

Some calls that compiled before now get the default method's wider type, and code that needs the narrower one no longer compiles:

- A call with explicit method type arguments after a guard on a method type parameter, such as `C[U16].f[U16]()` with guards `M <: U8` then `A <: U16`, is typed from the default, though the guard on `M` is false for `U16`.
- A call through a guard that mentions `this`, such as `A <: Cell[this->Foo ref] ref`, is typed from the default, even on a `ref` receiver, where the dispatched capability is the static one.
- A call on a receiver whose type argument is a union or tuple that contains a type parameter, such as `C[(T | None)]`, is typed from the default, though a guard such as `A <: Any val` gives the same answer for every `T`.

To keep such code compiling, match on the default method's wider result:

```pony
match C[U16].f[U16]()
| let x: U8 => env.out.print(x.string())
| let s: String => env.out.print(s)
end
```

## Stop child processes from inheriting descriptors Pony opens

A child process that a Pony program started some way other than `StartProcess` used to inherit every `File` the program had open, every TCP socket (listening, accepted, or connected) and every UDP socket, the runtime's own descriptors, and the trace log file when `--ponytracingoutput` named one. That covers a child started through FFI with `system`, `popen`, `posix_spawn`, `fork` and `exec`, or `CreateProcess`, and a child started by a C library the program links. An inherited listening socket keeps its port bound until the child exits, and on Windows an inherited file handle stops the program from removing the file while the child runs.

Pony now opens all of these close-on-exec (POSIX) or non-inheritable (Windows). On macOS, Pony sets the flag right after it creates a socket, a `StartProcess` pipe, or the trace log file, so a child that another thread starts in that moment can still get it. On Windows, the pipes `StartProcess` makes for a child used to be inheritable until the child's `ProcessMonitor` closed its ends of them; now they are inheritable only while `StartProcess` creates the child. `StartProcess` already gave its child only stdin, stdout, and stderr, so programs that only use `StartProcess` see no change.

To hand a descriptor to a child on purpose, open it yourself through FFI without the close-on-exec or no-inherit flag. For a socket you get as the `fd` argument of `_on_accept`, you can clear the flag through FFI before you start the child: `fcntl(fd, F_SETFD, 0)` on POSIX, or `SetHandleInformation(fd, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)` on Windows, where the socket descriptor is the handle.

## Fix a crash when a union receiver's members select different `iftype` specializations

A call through a union receiver whose members have `iftype` specializations crashed while generating code when the members selected specializations with different signatures:

```pony
primitive P1
  fun f[M: Any val](): U8 iftype M <: U8 => 1
  fun f[M: Any val](): (U8 | String) => 0

primitive P2
  fun f[M: Any val](): String iftype M <: U8 => "two"
  fun f[M: Any val](): (U8 | String) => 0

actor Main
  new create(env: Env) =>
    let u: (P1 | P2) = P2
    match u.f[U8]()
    | let n: U8 => env.out.print(n.string())
    | let s: String => env.out.print(s)
    end
```

Now the call through `P2` runs `P2`'s specialization and returns `"two"`.

A call through a union whose members select specializations with different result types is now accepted and typed with the members' default methods' result type. Before, `(Q1[U8] | Q2[U8]).g()` failed with "a member of the union type has an incompatible method signature", and generic code such as `fun apply(q: (Q1[X] | Q2[X])): (U8 | String) => q.g()` failed with "can't find a compatible 'g' method" when instantiated with `X = U8`.

In generic code, when a member's guard can't be decided yet, the call now takes every member's default method. Some generic calls that compiled before are now rejected: one whose members' defaults don't share a signature, and one where a member's default is partial, which now needs `?`.

## Fix destructuring a union of tuples that goes through a type alias

Destructuring assignment rejected a union of tuples when one member was a type alias for another union of tuples. With `type Inner is ((U8, U8) | (U16, U16))`, `(let a, let b) = x` with `x: (Inner | (I32, I32))` was rejected with "can't destructure a union using assignment", and the same union at a nested position crashed `ponyc`. Both now compile and destructure the value, the same as when the alias's union is written in its place.

A tuple pattern nested inside another, such as `(let a, (let b, let c)) = x`, also crashed `ponyc` when the inner position held an intersection of tuples. That's now an error, because a tuple can't be a member of an intersection type.

## Fix viewpoints such as `box->A` letting a `val` or `iso` hold mutable data

`ponyc` treated a viewpoint such as `box->A` or `trn->A`, where `A` is a type parameter whose capability set is `#any` or `#alias`, as sendable, for example inside a `recover` block. A `val` could then hold a `box` alias to an object that other code can still change through a `ref` alias:

```pony
class X
  var v: U8 = 0

class P
  fun box f[A: Any #any](x: box->A): Array[box->A] val =>
    recover val
      let a = Array[box->A]
      a.push(x)
      a
    end

actor Main
  new create(env: Env) =>
    let xr: X ref = X
    let shared: Array[X box] val = P.f[X ref](xr)
    xr.v = 42
```

When `A` is `X ref`, `box->A` is `X box`, and `X box` isn't sendable. `ponyc` now checks a viewpoint against every capability the viewpoint can give. This includes nested viewpoints such as `box->box->A`. Inside the `recover` block, `x` is now only a `tag`, and `a.push(x)` fails to compile. The same check applies wherever a type has to be sendable, so a `box->A` or `trn->A` parameter of a behaviour, an actor constructor, or a `new iso`, `new trn` or `new val` constructor is now rejected too.

Auto-recovery and field writes had the same problem, even without a type parameter. In `fun box f(y: this->X box)`, `y` is `X box` when code calls `f` on a `ref`. But `ponyc` auto-recovered `a` for `a.push(y)` on an `a: Array[X box] iso`, and it accepted `h.f = y` for an `h` that is `iso`. `ponyc` now checks every capability the viewpoint can give there too, so neither compiles. A constructor call that recovers to `val` or `iso` with an argument such as `x: box->A` no longer compiles either. Neither does a call on an `iso` receiver that returns a `box->A` alias into it.

A viewpoint that is sendable for every capability it can give, such as `val->A`, or `box->A` with `A: Any #share`, is still sendable.

## Fix checking an intersection against an interface

An intersection is a subtype of an interface when its members provide the interface's methods between them. That worked only when every member providing a method was written as a class, actor, primitive, trait or interface. A member written as a type alias, a type parameter, an arrow type or a union provided no methods, so programs like this one were rejected with "right side must be a subtype of left side":

```pony
interface I
  fun f(): U8
  fun o(): None

trait A
  fun f(): U8 => 0

trait B
  fun o(): None => None

type BB is B

class C is (A & B)

actor Main
  new create(env: Env) =>
    let x: (A & BB) = C
    let i: I = x
```

Such a member now provides the methods of the type it stands for: an alias its body, and an arrow its upper bound. In the constraint of a type parameter, an `&` can also combine type parameters and unions. There, a type parameter provides the methods of its own constraint, and a union, written out or through an alias, provides a method when every type in the union does.

An intersection also didn't match an interface whose method has `iftype` specializations when the first member with that method lacked the specializations and a later member had them. Now a later member provides them, whatever the order of the members.

## Stop StartProcess children from inheriting the runtime's signal handling

On Linux, macOS and the BSDs, a child started with `StartProcess` inherited signal state that the Pony runtime set up for itself. Two problems resulted.

First, on Linux, a signal sent to the child before it started its program could run the runtime's handler, and the child carried on as if no signal had arrived. So `dispose()` could fail to stop a child just started by a program with a `SignalHandler` for SIGTERM. The program's `SignalHandler` for SIGTERM ran instead, as if the program itself had received SIGTERM.

Second, signals the runtime ignores stayed ignored in the child's program: SIGPIPE everywhere, and on macOS and the BSDs every signal the program subscribes to with a `SignalHandler`. A child running `yes | head -1` saw its `yes` fail with "Broken pipe" instead of exiting on SIGPIPE. On macOS and the BSDs, a program with a SIGTERM handler started children that ignored SIGTERM, so `dispose()` didn't stop them.

Now the child starts with each signal disposition the program had before the runtime changed it. No runtime signal handler runs in the child. A signal the program started with ignored, as under `nohup`, stays ignored in the child.

Some children now act differently:

- A child that writes to its stdout or stderr after `dispose()` now gets SIGPIPE, unless the program started with SIGPIPE ignored. `dispose()` closes the pipes. A child that handles SIGTERM and prints while it cleans up now dies from SIGPIPE at that write instead of getting a write error.
- On macOS and the BSDs, a program that subscribes to a signal such as SIGINT, SIGHUP, SIGTSTP or SIGQUIT no longer starts children that ignore it. Ctrl-C, Ctrl-Z and a terminal hangup now stop or suspend the children too, as they already did on Linux.
- On Linux, a program started with a signal ignored that also subscribes to it used to start children with the default disposition for that signal. Now those children keep the ignore, as they already did on macOS and the BSDs. A shell without job control, such as one running a script, starts a background job with SIGINT and SIGQUIT ignored, for example. If the signal is SIGTERM, `dispose()`, which sends SIGTERM, no longer stops such a child. A program started with SIGTERM ignored that doesn't subscribe to it already had this behavior.

A child started at the same moment the program makes its first subscription to a signal, or disposes of its last one, can still get the wrong disposition for that signal.

## Fix a recursive interface accepting a class whose method returns the wrong capability

When an interface's method returns the interface itself, the check of whether a class is a subtype of the interface ignored the capability of that method's result. So this compiled, though `C.f` returns a `ref` where `I.f` requires an `iso^`:

```pony
interface I
  fun ref f(): I iso^

class C
  fun ref f(): C ref => this

actor Main
  new create(env: Env) =>
    let i: I = C
```

A program could use that to get an `iso` reference to an object it still held another reference to, and send it to another actor, or to write through a `box` reference returned where the interface promised a `ref`. The same was true when the capabilities differed only in a type argument, such as a method returning `I[String iso]` where the interface was checked as `I[String ref]`, and in a type parameter's constraint check. These programs are now rejected: the class isn't a subtype of the interface, or the type argument is outside its constraint.

A recursive interface whose method rotates the interface's type arguments, such as `fun rot(): I[B, C, D, A]` in `interface I[A, B, C, D]`, was rejected with "recursion through generic typeargs that grow at each level" when the rotation took four steps to repeat. It's now accepted.

## Fix a use-after-free when a Pony program exits

On Linux and Windows, a program could use memory the runtime had already freed as the program exited. On Linux, the runtime could also write 8 bytes to a file descriptor it had closed, which a file or socket could be using by then. This could happen when the runtime's I/O thread woke for another reason, such as a timer or a signal, just as the runtime was stopping it.

## Fix subtype checks that rejected recursive intersections

An intersection whose members provide an interface's methods between them is a subtype of the interface. The compiler rejected one when checking the interface's methods needed the same check again, as here, where `A.f` returns the intersection:

```pony
interface I
  fun f(): I
  fun o()

trait A
  fun f(): (A & B)

trait B
  fun o()

actor Main
  new create(env: Env) => None
  fun g(x: (A & B)): I => x
```

A class or trait with the same shape was accepted. The compiler also could reject an intersection when five or more checks of intersections against different interfaces nested through method results and the intersections' members were needed together, and it could reject an intersection checked at the end of a long chain of other checks, though it accepted the same intersection checked directly.

These programs now compile. The compiler still stops a chain of checks whose types keep getting larger, as for `Iter[A]` with a method that returns `Iter[(B, A)]`.

Because more types are now subtypes, an `iftype` condition or a `match` that tests for one of these types can now take a branch that it skipped before, and an `else` after such a test can become unreachable. With the types from the first example, this now fails to compile with "match is exhaustive, the else clause is unreachable":

```pony
primitive P
  fun g(x: (A & B)): String =>
    match x
    | let i: I => "i"
    else
      "other"
    end
```

Remove the `else`:

```pony
primitive P
  fun g(x: (A & B)): String =>
    match x
    | let i: I => "i"
    end
```

## Fix crashes when finalisers create objects whose finalisers allocate

When an actor was destroyed, or when primitive finalisers ran at shutdown, a finaliser could create an object with a finaliser of its own. If that object's finaliser also allocated, the program could crash, and some of those finalisers never ran. Now every pending finaliser runs when an actor is destroyed or primitive finalisers run, including the finalisers of objects that other finalisers create, and none of them crashes the program.

## Stop Pony programs from waiting up to a second to exit

A Pony program waited at exit for runtime threads that were sleeping, and nothing cut those sleeps short. The tracing thread, which every program starts whether or not it traces anything, slept for up to 640 ms. The pinned actor thread and idle scheduler threads slept for up to 500 ms. A program that finished its work in 80 ms could take 300 ms in all, and one that ran for a third of a second took more than a second.

Programs now exit much sooner. In our measurements, a program whose last work ran on its first scheduler thread exited within a few milliseconds of finishing it. One whose last work ran on another scheduler thread exited about 100 ms after, down from 0.5 to 1.1 s. While tracing is off, the tracing thread no longer polls.

When every scheduler thread is idle, new work now starts promptly. Before, it could wait up to 500 ms before an idle scheduler thread ran it, and work for a pinned actor could wait the same way on the pinned actor thread.

None of this holds on macOS older than 14.4, because the system function that ends a sleep early first shipped in macOS 14.4. There, idle scheduler threads and the pinned actor thread still sleep for up to 500 ms before they exit or pick up new work, and the tracing thread for up to 640 ms.

On Windows, idle scheduler threads and the pinned actor thread now run asynchronous procedure calls (APCs) that FFI code queues to them only when their wait ends, up to 500 ms later. Before, they ran them as soon as they were queued.

## Fix checks that ignored `iftype` method specializations

Several checks that follow a call into the method it runs checked the method's default instead of the `iftype` specializations the call can run. Programs could break the rules those checks enforce, and some valid programs were rejected.

When a method's default was `\noalloc\`, `ponyc` didn't require its specializations to be `\noalloc\` too. A class providing a `\noalloc\` trait method could add an allocating specialization, and a `\noalloc\` method calling through the trait would run it:

```pony
trait val Worker
  fun \noalloc\ work[T: Any val](x: T): USize

primitive Impl is Worker
  fun work[T: Any val](x: T): USize iftype T <: U8 =>
    Array[U8](100).size()
  fun \noalloc\ work[T: Any val](x: T): USize =>
    0

primitive Caller
  fun \noalloc\ run(w: Worker): USize =>
    w.work[U8](1)
```

`ponyc` now rejects a specialization that isn't `\noalloc\` when its default is.

These checks now look at every specialization the call can run with its type arguments, and at the default method when the call can run it:

- A virtual call from a `\noalloc\` method. For a union receiver, `ponyc` checks the method of each member type.
- A `_final` method's check that it doesn't create actors or send messages.
- The check that a method doesn't read a field it has consumed before reassigning it.
- The check that `Main`'s `runtime_override_defaults` calls only functions on primitives. For a union receiver, `ponyc` checks the method of each member type.

So this `_final`, which sent a message through a specialization, no longer compiles:

```pony
actor Sink
  be got() => None

class C
  let _s: Sink = Sink
  fun ping[T: Any val]() iftype T <: U8 => _s.got()
  fun ping[T: Any val]() => None

actor D
  let _c: C = C
  fun _final() => _c.ping[U8]()
```

When a guard depends on a type parameter that is still open, such as generic code that calls `ping[X]()` with its own `X`, `ponyc` counts the specialization as one the call can run. If the generic code is called while a field is consumed, the check of that field also uses the type arguments of that call, so it can leave the specialization out.

A `\noalloc\` method can now call a `\noalloc\` specialization when the call can't run a default that isn't `\noalloc\`. `ponyc` used to reject this program because the default isn't `\noalloc\`, although `work[U8]` never runs it:

```pony
trait val Worker
  fun \noalloc\ work[T: Any val](x: T): USize iftype T <: U8
  fun work[T: Any val](x: T): USize

primitive Caller
  fun \noalloc\ run_u8(w: Worker): USize =>
    w.work[U8](1)
```

## Fix `-` being rejected as the value of a long option

`--ponyhelp` says `--ponytracingoutput` takes `-` to write to stdout, but written as a separate argument, `--ponytracingoutput -` failed with "option requires an argument". Only `--ponytracingoutput=-` worked. Now a lone `-` after any runtime or ponyc long option that takes a value is that option's value, as it already was with `=`.

## Fix recursive types whose type arguments rotate through an invariant type argument

Two recursive type aliases that stand for the same type weren't subtypes of each other when their recursion swapped or rotated the type arguments inside an invariant type argument such as `Array`'s, as here:

```pony
type A[X1, X2] is (X1 | Array[A[X2, X1]])
type A2[X1, X2] is (X1 | Array[A2[X2, X1]])

actor Main
  new create(env: Env) =>
    let a: A[U8, U16] = U8(1)
    let b: A2[U8, U16] = a
```

The compiler rejected the assignment with "right side must be a subtype of left side". The same happened for two interfaces whose methods return each other through `Array` with the type arguments rotated. Because `Array`'s type argument is invariant, the compiler checks each level in both directions and gave up after four nested checks.

These programs now compile.

## Fix thread pinning on Windows

On Windows, `--ponypin` pinned only the first scheduler thread, and `--ponypinasio`, `--ponypinpinnedactorthread` and `--ponypintracingthread` pinned nothing. Each pinned thread now stays on the processor the runtime assigns to it. As on Linux, pinned scheduler threads go to separate physical cores before any core gets a second thread, up to the number of cores the process can use. On machines with more than 64 logical processors, pinned threads can be placed in any processor group.

## Fix an empty option value being left in the program's arguments

A runtime or ponyc long option given an empty value as a separate argument, such as `--ponytracingoutput ""`, took the empty value but also left `""` in the arguments. A Pony program saw an extra empty argument in `env.args`, and ponyc treated it as an extra package path. Now the empty value is removed with its option, as it already was with `--ponytracingoutput=`.

## Fix programs restricted to later hyperthreads getting too few schedulers

On Linux, a Pony program whose CPU affinity held only the second hyperthread of a core counted no core for it. Restricted to second hyperthreads only, for example `taskset -c 4` where CPUs 0 and 4 share a core, a program started no scheduler threads and hung, and it rejected every `--ponymaxthreads` value. With a mixed affinity, such as `taskset -c 0,5` where CPUs 1 and 5 share a core, it got fewer schedulers than the cores it could use. Now a CPU counts as a core when none of its lower hyperthread siblings is in the program's affinity, so a program gets one scheduler per core it can use.

## Fix calling a primitive's `_init` through a trait

Pony code can't call a primitive's `_init`; only the runtime calls it, once, at startup. Calling `_init` on the primitive was rejected, but calling it through a trait that the primitive provides compiled, and ran the primitive's `_init` a second time:

```pony
trait HasInit
  fun _init() => None

primitive P is HasInit
  fun _init() => None

actor Main
  new create(env: Env) =>
    let h: HasInit val = P
    h._init()
```

The compiler now rejects this call with "can't lookup an _init function that a primitive can provide". It does the same for a call through a union or a type parameter that resolves `_init` on such a trait, for a partial application, and for a call in one of the trait's own default methods. A call through an intersection is rejected with "couldn't find '_init'".

The rule covers any trait `_init` that a primitive could provide: a `box` or `val` function with no parameters and no type parameters. Calling such an `_init` through the trait is now rejected even when only classes or actors provide the trait:

```pony
trait T
  fun _init() => None

class C is T

actor Main
  new create(env: Env) =>
    let t: T = C
    t._init()
```

To keep a call like this, give the trait method another name, or call `_init` on the class's own type instead of the trait.

## Fix subscribing to SIGCHLD breaking `StartProcess` on macOS and the BSDs

On macOS and the BSDs, a program that subscribed to SIGCHLD with a `SignalHandler` couldn't get its `StartProcess` children's exit statuses: every `ProcessMonitor` reported `WaitpidError`. The runtime ignored a subscribed signal on these platforms, and an ignored SIGCHLD makes the system reap children before the program can. While SIGCHLD is subscribed, the runtime now gives it its default disposition instead of ignoring it, and `ProcessMonitor` reports the child's exit status. On macOS, a `SignalHandler` subscribed to SIGCHLD is now also notified when a child exits.

A child that your program starts outside `StartProcess` and doesn't wait for is also no longer reaped automatically while SIGCHLD is subscribed. A program that a child starts another way, such as through FFI `fork` and `exec`, now starts with SIGCHLD at its default disposition instead of ignored while SIGCHLD is subscribed.

## Require an exact capability for a concrete capability constraint

A type parameter constraint with a concrete capability, such as `[A: String box]` or `[A: String tag]`, accepted any type argument whose capability was a subtype of it. Generic code relies on that capability for aliasing and sendability, which capability subtyping doesn't keep: a `trn` aliases as `box`, not `trn`, and a `ref` isn't sendable although it's a subtype of `tag`. Programs could send a `String ref` to another actor or mutate a `String val`:

```pony
class Holder[A: String box]
  var x: A
  var y: A
  new create(a: A) =>
    x = a
    y = a

actor Main
  new create(env: Env) =>
    let s: String trn = recover trn String .> append("hello") end
    let h = Holder[String trn](consume s)
    let v: String val = (h.x = recover trn String end)
    h.y.append(" mutated")
    env.out.print(v)
```

This printed `hello mutated`. A concrete capability constraint now requires that exact capability, so `Holder[String trn]` is a compile error. To accept several capabilities, use a capability set such as `#read`, `#send`, `#share`, `#alias` or `#any`.

A constraint that names a type without a capability uses that type's default capability, so this change applies to it too. `[A: Stringable]` means `[A: Stringable box]`, so `Foo[String]` is now an error, because `String` is `String val`. `[A: Any]` means `[A: Any tag]`, so `Foo[String ref]` is now an error. Each member of a union type argument needs the exact capability: `(String box | None)` doesn't satisfy `[A: Any box]`, because `None` is `None val`.

When `ponyc` infers a type argument from a call's arguments and the inferred type doesn't satisfy the constraint, it now widens the type argument's capability to the most specific capability that the argument fits and that satisfies the constraint. With `fun take_box[A: String box](s: A)`, `ponyc` infers `A = String box` for `take_box(r)` with a `String ref`, so the call still compiles. With `[A: String tag]`, `ponyc` infers `A = String tag` for a `String ref` argument. Inference doesn't widen a type argument that comes from inside another type, such as `Array[A]`, from a tuple argument, from a constraint that names a later type parameter, or when no single capability is the most specific, such as a `String iso^` for `[A: String #read]`, which fits both `String ref` and `String val`.

A widened type argument is the one the call uses. With `fun id[A: String box](s: A): A`, `id(v)` for a `String val` returns a `String box`, so `let s: String val = id(v)` is now an error. In a method with `[A: String box]` that is called with a `String ref`, `iftype A <: String ref` now takes the `else` branch. Inference also keeps a default type argument when the default satisfies the constraint, the inferred type doesn't, and each argument can be passed as the default: with `[A: String #read = String box]`, `f(consume i)` for a `String iso` now compiles with `A = String box`, where it used to be an error.

If you wrote a type argument whose capability is a subtype of a concrete constraint, write the constraint's capability instead. Where that isn't possible, because the type argument is a type parameter or the type sits inside another type such as `Array[A]`, or where you need the argument's own capability in the method, change the constraint to a capability set such as `#read`:

Before:

```pony
Holder[String ref](s)
```

After:

```pony
Holder[String box](s)
```

## Require an exact capability from a viewpoint type argument

A type argument that is a viewpoint, such as `K->String trn`, could satisfy a concrete capability constraint such as `String box` even when, for some `K`, it is a `String trn`. That let a program instantiate a type parameter with a capability its constraint doesn't allow. This program aliased a `String trn` through a `Holder` whose constraint is `String box`, and changed a `String val`:

```pony
class Foo

class Holder[A: String box]
  var x: A
  var y: A
  new create(a: A) =>
    x = a
    y = a

primitive Mk[K: Any #read]
  fun make(s: K->String trn): Holder[K->String trn] =>
    Holder[K->String trn](consume s)

actor Main
  new create(env: Env) =>
    let s: String trn = recover trn String .> append("hello") end
    let h = Mk[Foo ref].make(consume s)
    let v: String val = (h.x = recover trn String end)
    h.y.append(" mutated")
    env.out.print(v)
```

This printed `hello mutated`. `ponyc` now requires every capability a viewpoint type argument can give to be in the constraint's capability: the exact capability for a concrete constraint, a member of the set for a capability set. So `Holder[K->String trn]` is a compile error, because with `K = Foo ref` it is a `Holder[String trn]`. The same applies to a `this->` type argument, because `this` can be `ref`, `val` or `box`, and to a capability set: `this->String iso` doesn't satisfy `#share`, because it is a `String iso` when `this` is `ref`.

When `ponyc` infers a type argument from an argument whose type is a viewpoint, such as a field read in a `fun box` method, it widens the type argument the same way it widens other inferred type arguments. `take_box(_s)` for a `_s: String ref` field and `fun take_box[A: String box](s: A)` infers `A = String box`, and `take(_s)` for an optional `_s: (String ref | None)` field and `[A: (String box | None)]` infers `A = (String box | None)`. A widened type argument is the one the call uses: with `fun id[A: String box](s: A): A`, `id(_s)` now returns a `String box`, not a `this->String ref`.

If you wrote a viewpoint type argument, write a type with the constraint's capability instead, or change the constraint to a capability set that holds every capability the viewpoint can give. For example, `this->String ref` can be `String ref`, `String val` or `String box`, and `#read` holds all three.

Before:

```pony
class Holder[A: String box]

class C
  let _s: String ref = String
  fun box holder(): Holder[this->String ref] => Holder[this->String ref]
```

After:

```pony
class Holder[A: String box]

class C
  let _s: String ref = String
  fun box holder(): Holder[String box] => Holder[String box]
```

## Fix `recover` letting code mutate a `val`

Three bugs in `recover` let code mutate a `val`.

`recover` treated an aliased `trn!` as a `trn`, not as the `box` that it is. A `val` can be bound to a `trn!`, so `recover iso` could make an `iso` from that `val`:

```pony
actor Main
  new create(env: Env) =>
    let v: String val = recover val String .> append("immutable") end
    let m: String iso = recover iso
      let b: String trn! = v
      b
    end
    m.append("-MUTATED")
    env.out.print("v=" + v)
```

This printed `v=immutable-MUTATED`. `recover` now uses the capability of the alias. A `recover iso`, `recover trn` or `recover ref` on a `trn!` is now a compile error, and a `recover` with no capability turns a `trn!` into a `val`, not an `iso`. A local bound to a `trn` without a type annotation is a `trn!`, so this can change the type of a `recover` even where the code never writes `trn!`. For the same reason, `recover iso` on an `iso!`, which is a `tag`, is now a compile error too.

A `recover` that returns a tuple can lift at most one element to `iso` or `trn`. `recover trn` didn't count an element that was already `trn`, so it could return a `trn` object beside the `trn` object in one of its fields:

```pony
class D
  var s: String ref = String

class A
  var f: D trn = recover trn D end

actor Main
  new create(env: Env) =>
    let p: (A trn, D trn) = recover trn
      let a: A ref = A
      (a, a.f)
    end
    (let at: A trn, let dt: D trn) = consume p
    let av: A val = consume at
    let dv: D val = av.f
    dt.s.append("mutated")
    env.out.print("av.f.s=" + dv.s)
```

This printed `av.f.s=mutated`. It is now a compile error.

A `recover` with no capability that returns a tuple also kept some elements as they were while it lifted another element to `val` or `iso`. The kept element could be a type parameter with an `#alias` or `#any` capability, such as `T!`, or a viewpoint such as `box->T!`. With a `ref` type argument, the kept element could be a `ref` or `box` alias of an object that the lifted element holds:

```pony
class Wrapper[T: Any #any]
  var inner: T!
  new ref create(t: T!) => inner = t

primitive P
  fun bad[T: Any #any](make_t: {(): T^} val): (Wrapper[T] val, T!) =>
    recover
      let t: T = make_t()
      let a: T! = t
      let w: Wrapper[T] box = Wrapper[T](a)
      (w, a)
    end

actor Main
  new create(env: Env) =>
    (let w: Wrapper[String ref] val, let m: String ref) =
      P.bad[String ref]({(): String ref => String .> append("immutable")} val)
    let v: String val = w.inner
    env.out.print("before=" + v)
    m.append("-MUTATED")
    env.out.print("after=" + v)
```

This printed `before=immutable` and then `after=immutable-MUTATED`. `ponyc` now rejects a tuple like this. When the two values are unrelated, recover the lifted element in its own `recover` and build the tuple outside it.

In the other direction, `recover` now accepts a sendable viewpoint element, such as `val->T`, beside a lifted element, whatever `T` is. Before, it rejected some of these, for example when `T` was a `ref` type.

## Fix process start and dispose signaling an unrelated process on Linux

When SIGCHLD was ignored or had `SA_NOCLDWAIT` set, the kernel reaped a child as soon as it exited, and another process could then take its pid. If that happened before `StartProcess` finished setting up the child, `StartProcess` sent SIGKILL to that pid, or started monitoring the other process. If it happened before the `ProcessMonitor` noticed the exit, disposing of the monitor sent SIGTERM to that pid.

On Linux, when falling back to opening the handle after `fork` (when the build lacks `clone3`, the system rejects `clone3` with an error other than `EFAULT`, or the program runs under ThreadSanitizer), `StartProcess` checks that the pid still belongs to one of the program's children before it uses it. If it doesn't, `StartProcess` returns a `ProcessError` with `ForkError` and sends no signal. `ProcessMonitor.dispose` now signals the child through a handle that refers only to the child. A signal can still reach the wrong process in three cases: on that fallback path, another child of the same program takes the pid, including an orphan that the kernel gives to a program running as PID 1 or as a child subreaper; on that fallback path, `StartProcess` fails to open the handle (for example, runs out of file descriptors) and the child exits while `StartProcess` cleans up; or a seccomp profile rejects signaling through the handle with an error other than `EBADF`. macOS and the BSDs still signal by pid.

## Fix large allocations freed on another thread staying unusable

When a scheduler thread freed a large allocation (more than 32 KiB) that a different scheduler thread had made, the memory could wait on the freeing thread until 32 frees of that thread's memory had piled up, or until the freeing thread went idle. The thread that made the allocation couldn't reuse that memory while it waited, so it reserved more. On 32-bit platforms, this could use up the address space and abort the program with "out of memory".

Now a freed allocation larger than 32 KiB goes back to the thread that made it no later than when the freed memory waiting for that thread adds up to 1 MiB, and an allocation larger than 1 MiB goes back at once. As before, the freeing thread first keeps a few freed allocations of each size up to 1 MiB for its own reuse.

## Fix `recover` lifting an outer reference through a tuple element or `.>`

Inside `recover`, a non-sendable local, parameter or `this` from outside the `recover` is a `tag` when code uses it as a value. The compiler didn't apply that rule to two forms, so `recover` could lift the outer reference itself to `val` or `iso` while code outside still held it as a `ref`.

The first form reads an element of an outer tuple:

```pony
actor Main
  new create(env: Env) =>
    let s: String ref = String .> append("immutable")
    let t: (String ref, U8) = (s, 1)
    let v: String val = recover val t._1 end
    env.out.print("before=" + v)
    s.append("-MUTATED")
    env.out.print("after=" + v)
```

This printed `before=immutable` and then `after=immutable-MUTATED`.

The second form chains a method with `.>`, whose result is the receiver:

```pony
class Cell
  var n: U8 = 0
  fun ref bump(): U8 => n = n + 1

actor Main
  new create(env: Env) =>
    let outer: Cell ref = Cell
    let c: Cell iso = recover iso outer.>bump() end
    let v: Cell val = consume c
    outer.n = 99
    env.out.print("v.n=" + v.n.string())
```

This printed `v.n=99`.

Now a non-sendable element of an outer tuple, and the result of `.>` on a non-sendable outer reference, are `tag` when code uses them as a value inside `recover`. Both programs above are now compile errors. Code that binds such an element or chain result to a local inside the `recover` now gets a `tag` local, as it already does when it binds the outer reference itself. Code can call a method on such an element or chain result only when the method's arguments and result are all sendable, as on the outer reference itself. For a `.>` chain result this check is new: a method call on it that takes a non-sendable argument or returns a non-sendable result is now a compile error.

## Remove unsafe `Array.unchop` and `String.unchop`

`Array.unchop` and `String.unchop` are gone. They weren't memory safe.

`unchop` merged two `iso` values when one had no spare capacity and its data ended at the address where the other's data began. Two values that came from separate allocations can sit next to each other in memory and pass that check. The merged value then covered memory that belonged to a different allocation. The garbage collector could free that memory and reuse it for another object, so writes through the merged value could change the other object.

A safe zero-copy merge needs a change to how the runtime tracks allocations, and that change isn't designed yet. Until then, join two values by appending one to the other. This copies the second value's data. If the first value doesn't have enough spare capacity for that data, `append` also copies the first value's data into a new allocation.

Before:

```pony
match (consume a).unchop(consume b)
| let merged: Array[U8] iso => process(consume merged)
| (let a': Array[U8] iso, let b': Array[U8] iso) =>
  a'.append(consume b')
  process(consume a')
end
```

After:

```pony
a.append(consume b)
process(consume a)
```

The same change applies to `String`.

`append` doesn't accept an `Array` of `iso` elements. Reverse the second array and pop its elements onto the first, so they keep their order:

```pony
b.reverse_in_place()
a.reserve(a.size() + b.size())
try
  while b.size() > 0 do a.push(b.pop()?) end
end
```

## Remove unchecked pointer offsets

Without using FFI, Pony code could build a pointer at any offset from an `Array` or `String`, including past the end of its memory. `Pointer.offset` accepted any offset, and so did the offset parameter of `cpointer`. A pointer past the end of an allocation can point into memory that another actor owns. When that pointer was sent in a message, the garbage collector read the other actor's memory from the wrong actor, which is a data race.

`Pointer.offset` is now private to the `builtin` package. `Array.cpointer` and `String.cpointer` no longer take an offset; `cpointer()` returns a pointer to the start of the value's memory. To get a pointer at an offset, use the new partial `cpointer_at(offset)?`. The offset counts elements for an `Array` and bytes for a `String`. `cpointer_at` raises an error when the offset isn't 0 and is `space()` or greater. A null-terminated `String` also allows offset `space()`, which is the extra byte it keeps for its terminator.

`cpointer_at` checks only the pointer. If C reads or writes the data, keep the length within `size() - offset`:

Before:

```pony
@write(fd, data.cpointer(sent), data.size() - sent)
```

After:

```pony
if sent < data.size() then
  try @write(fd, data.cpointer_at(sent)?, data.size() - sent) end
end
```

`cpointer_at(size())?` can raise, depending on the value's spare space. Code that passed C a pointer at `size()` with a length of 0 must pass `cpointer()` instead:

Before:

```pony
@f(buffer.cpointer(buffer.size()), 0)
```

After:

```pony
@f(buffer.cpointer(), 0)
```

Code that called `.offset(n)` on a pointer it got from `cpointer()` should call `cpointer_at(n)?` on the `Array` or `String` instead. Code that offset a pointer it got from C has no `Array` or `String` to call `cpointer_at` on. Convert the pointer to an address with `usize()`, add the offset in bytes, and pass the address to a C function declared to take a `USize`:

Before:

```pony
use @memcpy[Pointer[U8]](dst: Pointer[U8] tag, src: Pointer[U8] tag, n: USize)

@memcpy(out.cpointer(), from_c.offset(n), len)
```

After:

```pony
use @memcpy[Pointer[U8]](dst: Pointer[U8] tag, src: USize, n: USize)

@memcpy(out.cpointer(), from_c.usize() + n, len)
```

`RuntimeBackend.sendv` now raises an error when `first_buffer_byte_offset` is greater than the size of the first buffer. Before, the length of the first buffer wrapped around. On Windows, the operating system got a length far past the end of the buffer. On other platforms, the send failed with an error.

## Fix a crash when clearing a String that has no allocated memory

`String.clear()` and `String.unshift(0)` crashed with a segfault on a string that has no allocated memory. Some empty strings have no allocated memory, for example one left by `trim_in_place(0, 0)` or `chop(0)`, or one built with `String.from_iso_array` from an empty array:

```pony
let s = String .> append("hello")
s.trim_in_place(0, 0)
s.clear()   // used to segfault
```

Both now empty the string without crashing.

## Pass the read buffer to net backend receive methods

`TCPBackend.receive`, `UDPBackend.recvfrom`, and `ConnectedUDPBackend.recvfrom` used to take a pointer and a byte count. Nothing checked the count against the memory behind the pointer, so code without FFI could make the kernel write past the end of an array. They now take the array itself, read into it, and return it. The runtime backends take the length from the array, so a receive can't write past it.

`receive` reads into the array from index `offset` to its end and returns the array with the number of bytes received. An `offset` that isn't below the array's size returns `SocketResultError` and the unchanged array. `recvfrom` reads at most the array's size and returns the array truncated to the bytes received.

Before:

```pony
fun ref receive(event: AsioEventID, buffer: Pointer[U8] tag, size: USize)
  : (SocketResult, USize)

fun ref recvfrom(event: AsioEventID, buffer: Pointer[U8] tag, size: USize)
  : (SocketResult, USize, NetAddress iso^)
```

After:

```pony
fun ref receive(event: AsioEventID, buffer: Array[U8] iso, offset: USize)
  : (SocketResult, USize, Array[U8] iso^)

fun ref recvfrom(event: AsioEventID, buffer: Array[U8] iso)
  : (SocketResult, NetAddress iso^, Array[U8] iso^)
```

If you wrote your own backend, for example a fake for tests, change these methods to the new signatures. Write into the array with `copy_from` instead of through the pointer. `copy_from` grows the array when the copy runs past its end, so limit the length to `buffer.size() - offset` for `receive` and to `buffer.size()` for `recvfrom`. A `receive` must first return `SocketResultError` when `offset` isn't below `buffer.size()`. It must leave the array's size unchanged and, on `SocketResultOk`, report at least 1 byte and no more than `buffer.size() - offset`. `TCPConnection` now closes the connection when a `receive` breaks one of these rules. A `recvfrom` must return the array truncated to the bytes it received: `UDPSocket` and `ConnectedUDPSocket` deliver the whole array it returns.

## Fix `match` letting a later case alias an `iso` that an earlier case exposed

A `match` on an ephemeral operand, such as `consume s`, checked each case against the operand on its own. An earlier case could bind the operand with a weaker capability, expose it through its guard, fail, and fall through to a later case that bound the same object as `iso`:

```pony
class Holder
  var alias: (String ref | None) = None
  new ref create() => None
  fun ref steal(s: String ref): Bool =>
    alias = s
    false

actor Main
  new create(env: Env) =>
    let h: Holder ref = Holder
    let s: String iso = recover iso String .> append("hi") end
    match consume s
    | let r: String ref if h.steal(r) => None
    | let i: String iso =>
      let v: String val = consume i
      match h.alias
      | let r2: String ref => r2.append("!")
      end
      env.out.print(v)
    end
```

This printed `hi!`: code changed a `String val` through a `String ref`. It is now a compile error.

An earlier case exposes the operand when its guard references a capture of the operand, or when a value pattern passes the operand to `eq()` or references such a capture. A later case uses the operand when it binds it or passes it to `eq()`. When one value can reach both, and the two capabilities can't refer to the same object, such as `iso` and `ref`, or `iso` and `box`, the later case is a compile error. A later case that no exposed value can reach still compiles, such as `| let s: String iso =>` after `| None =>` on a `(String iso | None)` operand.

Code that tests an `iso` capture in a guard and then captures `iso` again in a later case is now rejected, because the guard can keep or send the first capture:

```pony
match consume msg
| let m: Msg iso if m.urgent() => handle_urgent(consume m)
| let m: Msg iso => handle(consume m)
end
```

Match once and test in the case body instead:

```pony
match consume msg
| let m: Msg iso =>
  if m.urgent() then handle_urgent(consume m) else handle(consume m) end
end
```

A value pattern on such an operand, such as `| "quit" =>` before `| let s: String iso =>`, is also rejected: the pattern passes the operand to `eq()` as `String box`, and `box` and `iso` can't refer to the same object. Capture once and compare in the body instead: `| let s: String iso => if s == "quit" then ... else ... end`.

## Fix garbage collection of tuples in unions

When a union held a tuple with an element whose type is an interface or trait, such as `Any val`, or a union with a tuple member, such as `((String val, USize) | None)`, and the program assigned it a tuple whose element is itself a tuple, the garbage collector didn't trace the objects in that element, in an actor's own fields or when the value was sent:

```pony
let t: ((String val, USize), U32) = ((s, 1), 7)
let u: ((((String val, USize) | None), U32) | None) = t
```

The garbage collector could free `s` while `u` still held it. The same happened when the element held a tuple boxed with another type, such as a union of tuples:

```pony
let p: ((String val, USize) | (String val, U8)) = (s, USize(1))
let t: (((String val, USize) | (String val, U8)), U32) = (p, 7)
let u: (((String val, (USize | U8)), U32) | None) = t
```

The garbage collector now traces those objects.

The garbage collector also crashed when a union held a tuple with a bare lambda, a struct or a `Pointer` in an element where another tuple member of the union has an object type or a different struct type, such as `((Any val, U32) | (@{(): None}, U32) | None)` or `((S ref, U32) | (T ref, U32) | None)` where `S` and `T` are structs. When such a union held an object in that element instead, such as a `(Foo ref, U32)` in `((S ref, U32) | (Foo ref, U32) | None)` where `Foo` is a class, the garbage collector read the object as the struct. It could then free objects that the program still used. The same happened in an element whose type is a union with a struct member, such as `(((S ref | Foo ref), U32) | None)`, and in a field of a union type with a struct member and members of different capabilities, such as `(S ref | Foo ref | String val | None)`. The garbage collector now reads each element as the type of the value it holds.

## Fix memory corruption when reading a Unix domain socket's address

Asking for the address of a Unix domain socket wrote past the end of the `NetAddress` that received it and corrupted the memory after it. This happened with `sockname` and `peername` on `RuntimeBackend` and `ConnectedUDPRuntimeBackend`, with `sockname` on `UDPRuntimeBackend`, and with `recvfrom` on both UDP runtime backends when the datagram came from a Unix domain socket. Now the runtime cuts the address short so that it fits in the `NetAddress`. A `NetAddress` for a Unix domain socket holds the family and only the start of the path. `ip4()` and `ip6()` both return `false` for it, and `name()` raises an error. On Windows, `sockname` and `peername` on a Unix domain socket now return `false` instead of `true`.

## Reject `this->` viewpoints in behaviours and constructors

A `this->` viewpoint is only valid in a `fun box` method, and `ponyc` rejected it in a `fun ref` or `fun val`. It accepted it, though, in a behaviour, in a constructor written without a capability, and in a `new box` constructor:

```pony
class C
  new create(x: this->String ref) =>
    let y: this->String ref = x

actor A
  be foo(x: this->String val) => None
```

Each `this->` here is now a compile error: `can only use 'this' for a viewpoint in a box function`. A `this->` viewpoint makes a `fun box` signature follow the capability of the receiver it is called on. A behaviour or constructor has one fixed receiver: `this` is `ref` there, and `ref->T` is `T`, so remove `this->`:

```pony
class C
  new create(x: String ref) =>
    let y: String ref = x

actor A
  be foo(x: String val) => None
```

## Fix `RuntimeBackend.sendv` sending uninitialized memory for an out-of-range `from` and `count`

`RuntimeBackend.sendv` is supposed to raise an error when `data` has fewer than `from + count` entries. When `from + count` was larger than `USize.max_value()`, `sendv` didn't raise. Instead it crashed or sent bytes from arbitrary memory to the peer. It also returned a result instead of raising when `from` was past the end of `data` and `count` was 0. Now `sendv` raises an error for any `from` and `count` that reach past the end of `data`.

## Reject matching a tuple out of an `Any tag`

A `match` or `as` could extract the elements of a tuple held as an `Any tag`, or as another empty interface with a `tag` capability. A `tag` is opaque, so the garbage collector doesn't trace the tuple's elements through it, and the extracted elements could already be freed:

```pony
actor Holder
  var _saved: Any tag = None
  new create() =>
    _saved = (Foo, USize(1))
    extract()

  be extract() =>
    match _saved
    | (let f: Foo tag, _) => None // f could point at a freed Foo
    end
```

This is now a compile error. The same applies when the `Any tag` is inside a tuple or a union, such as a field of type `((Any tag, U32) | None)`, and to an empty interface whose capability can be `tag`, such as a type parameter constrained by `Any`, `Any #share` or `Any #alias`. Keep the tuple with a capability that can read it, such as `Any val`, if you need to match its elements later:

```pony
actor Holder
  var _saved: Any val = None
  new create() =>
    _saved = (recover val Foo end, USize(1))
    extract()

  be extract() =>
    match _saved
    | (let f: Foo val, _) => None
    end
```

Generic code that matches a tuple out of an unconstrained type parameter still compiles. When the type argument is an empty interface with a `tag` capability, such as `Any tag`, that case no longer matches at runtime.

## Fix crashes when socket calls are given `AsioEvent.none()`

`RuntimeBackend.accept`, `RuntimeBackend.receive`, `RuntimeBackend.sendv`, and `recvfrom` on `UDPRuntimeBackend` and `ConnectedUDPRuntimeBackend` crashed the program when the event was `AsioEvent.none()`, such as the event a failed `listen` or `bind` returns. On Windows, the two `recvfrom` calls were already safe. Now `accept` returns `-1`. `receive` and `sendv` return `SocketResultError` with a count of 0. The two `recvfrom` calls return `SocketResultError` and an empty buffer.

## Allow calling a bare method directly from a `\noalloc\` method

A `\noalloc\` method rejected a call to a bare method (`fun @`) with `a 'noalloc' method cannot call a bare lambda`, even when the call went to that method on a receiver that isn't a bare lambda:

```pony
primitive P
  fun @add(a: U64, b: U64): U64 => a + b
  fun \noalloc\ f(): U64 => P.add(1, 2)
```

This now compiles. A call through a bare lambda value, such as `f(42)` with `f: @{(U32): U32}`, is still rejected, because the compiler can't check the code that such a call runs. A bare method called through a trait receiver now gets the same check as any other trait call: it compiles when the trait declares the method `\noalloc\`.

## Fix a timer cancel that could read from an unrelated file on Linux

On Linux, when a program stopped a timer at the moment it expired, the runtime could read up to 8 bytes from whatever file had just taken the timer's file descriptor number. Timers stop when you dispose of a `Timers` or cancel its last timer, and when a `TCPConnection` finishes connecting or closes. The file read from could be another timer, which then stopped firing; a signal, whose delivery was lost; a socket, pipe or file, which lost up to 8 bytes of its data; or a pipe or socket in blocking mode with no data waiting, which stopped every timer, network connection and other asynchronous I/O event in the program. Stopping a timer no longer reads from other files.

## Fix `is` for the same object seen through different types

`is` returned `false` for the same object or value seen through two different types in these cases:

- two spellings of the type arguments of a generic class, actor, or struct, such as `G[(String val | None)]` and `G[(None | String val)]`
- a concrete type and an abstract type with a different capability, such as `C box` and `Any ref`, or `U32 box` and `Any val`

```pony
let c: C ref = C
let a: C box = c
let b: Any ref = c
env.out.print((a is b).string()) // printed false
```

In each of these cases, `is` now returns `true` when the two sides hold the same object or value.

## Reject calling a behaviour from a `\noalloc\` method

Calling a behaviour sends a message, and sending a message allocates, even when the behaviour itself is `\noalloc\`. Type checking still accepted a `\noalloc\` method that called a behaviour. Debug builds compiled these programs, and release builds rejected them at link time with an error that said `performs an FFI call`:

```pony
actor A
  be \noalloc\ notify() => None

primitive Caller
  fun \noalloc\ call_it(a: A) => a.notify()
```

A `\noalloc\` method that calls a behaviour is now a compile error in every build: `a 'noalloc' method cannot call a behaviour, because calling one sends a message`.

## Fix a process monitor reporting another process's exit status on Linux

On Linux, if C code in a program reaped a child that a `ProcessMonitor` was watching, for example with `waitpid(-1)`, the monitor could later collect a different process. Once the child was reaped, another child of the program could get the same process id. The first monitor then reported that process's exit status as its own, and the second process's monitor failed with `WaitpidError`. On Linux 5.4 and later, a monitor no longer collects a process that took its child's process id after the child was reaped, unless a seccomp profile blocks waiting on a process file descriptor.

## Reject private constructors on interfaces

An interface can't have private methods, and `ponyc` rejected a private `fun` or `be` on one. It accepted a private constructor, though, written on the interface or inherited from a trait. A type satisfies an interface when it has a matching version of each method the interface declares, so code in another package could declare an interface with only a private constructor and use it to call a class's private constructor:

```pony
// In package lib:
class Secret
  let x: U64
  new _make() => x = 99

// In another package:
use "lib"

interface Maker
  new _make()

primitive Forge
  fun make[A: Maker ref](): A => A._make()

actor Main
  new create(env: Env) =>
    let s: Secret = Forge.make[Secret]()
```

`Forge.make[Secret]()` built a `Secret` through its private constructor. A private constructor on an interface is now a compile error: `interfaces can't have private methods, only traits can`. If you need a private constructor in a type parameter's constraint, use a trait instead. A type provides a trait only when it lists the trait in its `is` clause:

```pony
trait _Maker
  new _make()

class Foo is _Maker
  new _make() => None

primitive Make
  fun make[A: _Maker ref](): A => A._make()
```

## Reject constructing an `embed` field in a loop body or a `try`

An `embed` field is stored inline and constructed in place, so it can be constructed only once. Earlier versions of `ponyc` let a loop body or a `try` expression construct one, including a `break` value inside a `try` in a loop body. A loop body that ran twice constructed the field twice at the same address, and a `try` body could construct it and then raise an error, so the `else` clause constructed it again. The second construction overwrote an object that code could already hold, which changed its `let` fields and skipped its `_final`:

```pony
class Holder
  embed item: Item
  new create(saved: Array[Item box]) =>
    var i: U64 = 0
    item = while i < 2 do
      i = i + 1
      Item(i, saved) // both runs construct item at the same address
    else
      Item(99, saved)
    end
```

Each of these is now a compile error, `an embedded field must be assigned using a constructor`, with one of these reasons: `a loop body can run more than once, so it can't construct an embedded field`, `a try expression can't construct an embedded field`, or `a break value inside a try can't construct an embedded field`. A loop can still construct an `embed` field in a `break` value outside a `try`, or in its `else` clause, because each of those runs at most once:

```pony
    item = while i < 2 do
      i = i + 1
      if i == 2 then break Item(i, saved) end
      continue
    else
      Item(99, saved)
    end
```

To construct one from a value that can fail, compute the value first and then construct the field with a direct constructor call, such as `let n = try foo()? else 0 end` followed by `item = Item(n)`. You can also make the field a `let` instead of an `embed`.

## Don't run `_final` on an object whose partial constructor failed

When a partial constructor raised an error, Pony still ran the object's `_final`, and the `_final` of each of its `embed` fields. Those finalisers could read fields that the constructor never set:

```pony
use @malloc[Pointer[U8]](size: USize)
use @free[None](ptr: Pointer[U8] tag)

class Buffer
  let _ptr: Pointer[U8]
  new create(size: USize) ? =>
    if size == 0 then error end
    _ptr = @malloc(size)
  fun _final() => @free(_ptr)

actor Main
  new create(env: Env) =>
    try Buffer(0)? end
```

Here `Buffer._final` passed an unset pointer to `free`.

Now, if a partial constructor raises an error, `_final` doesn't run on the object or on its `embed` fields. This is also true when the constructor set every field, or stored `this` somewhere, before it raised.

So `_final` is no longer a cleanup path for a constructor that raises an error. Before the constructor raises, release anything it acquired, such as a file descriptor:

```pony
use @open[I32](path: Pointer[U8] tag, flags: I32)
use @close[I32](fd: I32)

class Handle
  let _fd: I32
  new create(path: String, ok: Bool) ? =>
    _fd = @open(path.cstring(), 0)
    if _fd == -1 then error end
    if not ok then
      @close(_fd)
      error
    end
  fun _final() => @close(_fd)

actor Main
  new create(env: Env) =>
    try Handle("/dev/null", false)? end
```

 An `embed` field that the constructor built before it raised doesn't run its `_final` either, so it can't release what it holds. Make it a `let` field if its `_final` must run.

## Fix release builds rejecting `\noalloc\` behaviours reached through a trait

A `be \noalloc\` can implement a trait's `fun \noalloc\`. When code called that function through the trait, release builds failed at link time, even when the calling method wasn't `\noalloc\`:

```pony
trait Notified
  fun \noalloc\ notify()

actor Worker is Notified
  be \noalloc\ notify() => None

  be run() => _notify(this)

  fun _notify(n: Notified box) => n.notify()

actor Main
  new create(env: Env) => Worker.run()
```

The error said `function 'Worker_box_notify_o' is marked \noalloc\ but performs an FFI call`. The same failure happened when a trait declared a `be \noalloc\` and the actor's `be` took a parameter that is traced differently, such as `String tag` for the trait's `String val`. These programs now compile. In release builds, a `\noalloc\` method that calls `notify` through the trait still fails at link time.

## Apply a type alias's capability under a viewpoint in its body

A capability written on a type alias reference replaces the capability of each type it reaches in the alias body, including a type on the right side of `->`. When that type wasn't a type parameter, the compiler applied the viewpoint first and then replaced the result's capability, so the viewpoint was lost:

```pony
type B is (box->String ref | U8)

// Before: B iso was (String iso | U8 iso).
// Now: B iso is (String tag | U8 iso), because box->String iso is String tag.
```

The same type written through a type parameter, such as `type B2[T] is (box->T | U8)` with `B2[String ref] iso`, already gave `(String tag | U8 iso)`. The two forms now agree. The same applies when the right side of `->` is an alias written with `!` or `^`, such as `box->S!`: the capability applies to `S`, and then the `!` applies to the result.

Because the viewpoint now applies, some capabilities are weaker than before, and code that relied on the old result no longer compiles. For example, `B ref` is now `(String box | U8 ref)`, so it is no longer a subtype of `(String ref | U8 ref)`. To keep the old type, write it without the viewpoint:

```pony
// Before: B ref was (String ref | U8 ref).
type B is (box->String ref | U8)

// After: write the type you want directly.
type B is (String ref | U8)
```

A capability set such as `#read` on such an alias now leaves a viewpoint in the type, so it can't be used in a type constraint or an `iftype` condition, the same as the type parameter form.

## Fix calls and matches through an interface that a value reached through another type

A program could compile and then print a wrong value, take the wrong `match` branch, or crash. This happened when a value of a class reached an interface through another type, and one of the class's methods returns the class with new type arguments:

```pony
primitive P1
class W[X]

interface I
  fun f(): I
  fun o(): U32

trait A
  fun f(): A
  fun o(): U32

class Q[X] is A
  let _n: U32
  new create(n: U32) => _n = n
  fun f(): Q[W[X]] => Q[W[X]](_n + 1)
  fun o(): U32 => _n

actor Main
  new create(env: Env) =>
    let a: A = Q[P1](1)
    let i: I = a
    env.out.print("o " + i.o().string())
```

This printed a number such as `o 1967680080` instead of `o 1`. The compiler accepted the program because `Q[P1]` is a subtype of `A`, and `A` is a subtype of `I`, but the code it generated for `I` didn't include `Q[P1]`. The same happened when the type in between was an interface or intersection that the program uses as a type, a constraint of a type parameter that the class lists after `is`, or the trait of a default method that returns `this` as `I`. The program now prints `o 1`, and a `match` against `I` takes the `I` branch.

A program that calls `f` through `I` and also uses `Q[P1]` as an `A` now fails to compile with `reached the maximum type instantiation depth of 128 during reachability analysis`. Compiling `f` for `Q[P1]` needs `f` for `Q[W[P1]]`, which needs `f` for `Q[W[W[P1]]]`, without end. This includes a program that calls `f` through `I` only on other types. Some of these programs compiled before, because the compiler had wrongly left `Q[P1]` out of `I`. A program that called `f` through `I` on a `Q[P1]` crashed.

## Reject an interface that inherits a `\noalloc\` method

An interface can't declare a `\noalloc\` method, but it could inherit one from a trait it provides, and a `\noalloc\` method could then call that method through the interface:

```pony
trait T
  fun \noalloc\ f(): U64

interface I is T

primitive P
  fun \noalloc\ call_i(i: I): U64 => i.f()
```

Any type with an `f(): U64` method satisfies `I`, whether or not its `f` allocates. So the call in `call_i` could allocate. `interface I is T` is now a compile error: `interface I inherits the 'noalloc' method f, but interfaces can't have 'noalloc' methods`. Use a trait instead of an interface when its methods must be `\noalloc\`. If you need structural typing, remove `is T` from the interface and declare the methods you need without `\noalloc\`.

## Fix ponyc looking for glibc in the wrong directory on Debian i386

On 32-bit x86 Debian, ponyc looked for the C library in `/usr/lib/i686-linux-gnu`. Debian keeps it in `/usr/lib/i386-linux-gnu`. ponyc didn't find `crt1.o` there, so it couldn't link a program.

ponyc now looks in `/usr/lib/i386-linux-gnu`, `/lib/i386-linux-gnu` and `/usr/include/i386-linux-gnu` for every 32-bit x86 Linux target, whichever of `i386`, `i486`, `i586` or `i686` the target triple names. It no longer looks in `/usr/lib/i686-linux-gnu`, `/lib/i686-linux-gnu` or `/usr/include/i686-linux-gnu`.

## Check type arguments against each capability of a viewpoint constraint

When a type parameter's constraint became a viewpoint, such as `L->String ref`, a type argument only had to meet one of the capabilities the viewpoint can give, and the program compiled. This program stores a `String ref` in `Holder2`, whose `B` is `String val` when `L` is `Foo val`, and reads it back as a `String val` while the `ref` alias still exists:

```pony
class Foo

class Holder2[B: String #read, A: B]
  var _b: (B | None) = None
  fun ref put(a: A) => _b = a
  fun ref take(): (B | None) => _b = None

primitive Mk[L: Any #read]
  fun make(): Holder2[L->String ref, String ref] =>
    Holder2[L->String ref, String ref]

actor Main
  new create(env: Env) =>
    let h = Mk[Foo val].make()
    let s: String ref = String .> append("hello")
    h.put(s)
    match h.take()
    | let v: String val => s.append(" mutated"); env.out.print(v)
    end
```

This printed `hello mutated`: a `String val` changed through a `ref` alias. `A`'s constraint `B` is `L->String ref`, which is `String ref`, `String val` or `String box` depending on `L`. A type argument must now meet such a constraint for every capability the viewpoint can give, so `String ref` is outside `A`'s constraint and the program doesn't compile. A type argument that is the same viewpoint meets it:

```pony
primitive Mk[L: Any #read]
  fun make(): Holder2[L->String ref, L->String ref] =>
    Holder2[L->String ref, L->String ref]
```

The same rule applies when a method's type parameter constraint becomes a viewpoint. For example, a class `C[B: String #read]` with `fun f[A: B](a: A)` is no longer a subtype of an interface whose `f` takes `A: String val` when `B` is `L->String ref`.

A type argument linked to the viewpoint only through its own constraint, as `M` in `class K[L: String #read, M: L]` with `Holder2[L->String ref, M]`, is now rejected too, though it meets the constraint for every `L`. [#7663](https://github.com/ponylang/ponyc/issues/7663) tracks accepting it again.

## Fix `is` returning true for values of two different integer types

`is` on values of two different integer types of the same size returned `true` when the bits were equal. This happened in generic code, and for tuples that hold such integers in any code. Values of different types never have the same identity, and the same comparison on boxed values already returned `false`.

```pony
primitive P
  fun same[A: Any val, B: Any val](a: A, b: B): Bool => a is b

actor Main
  new create(env: Env) =>
    env.out.print(P.same[I64, U64](0, 0).string())

    let a: Any val = I64(0)
    let b: Any val = U64(0)
    env.out.print((a is b).string())
```

This printed `true` then `false`. It now prints `false` twice. `isnt` had the matching error and returned `false`. The fix covers every pair of integer types of the same size, such as `I32` and `U32` or `I8` and `U8`.

A tuple comparison needed no generic code. This also returned `true` and now returns `false`:

```pony
let a: (I64, U8) = (0, 1)
let b: (U64, U8) = (0, 1)
a is b
```

## Reject structs and bare types as members of union and intersection types

A struct value and a bare lambda have no object header that identifies their type at runtime. When one of them was a member of a union or intersection type, some programs that compiled crashed or gave wrong results. Taking the `digestof` of a value that an `if` or `iftype` formed from a struct or a bare lambda and another type could segfault, and comparing such a value with `is` could give the wrong answer. A field whose type was a union or intersection with a `NullablePointer` member made a debug build of the compiler abort. In other cases, the compiler reported an error that didn't say what was wrong, such as "right side must be a subtype of left side".

The compiler now rejects a struct or a bare type as a member of a union or intersection type. That covers the types a program writes, including through a type alias or on the right side of `->`, and the types the compiler forms from values:

- the value of an `if`, `ifdef`, `iftype`, `match`, `while`, `for`, `repeat` or `try` whose branches have a struct or a bare type together with a type that isn't bare, when the program uses the value. An `iftype` is accepted when its value goes directly to a variable, a field, a method or lambda parameter, or a method result with a declared type, and each branch fits that type.
- the element type of an array literal without a type annotation
- the type of a local that destructures a union of tuples

```pony
struct S

primitive P
  fun f(x: (S | None)) => None
  // Error: S ref is a struct, so it can't be a member of a union type

  fun g(c: Bool, s: S) =>
    let x = if c then s else None end
    // Error: this expression's value would have the type (S ref | None val^),
    // and a struct can't be a member of a union type
```

A struct on the right side of `->` can't be a type argument now either, the same as a struct written directly. For example, `Cell[this->S]` was accepted, and taking the `digestof` of a `Cell[this->S]` field whose type was `(A | U64)` could segfault.

`Pointer` and `NullablePointer` are structs, so this applies to them too. To hold an optional struct, use `NullablePointer[S]` instead of `(S | None)`:

```pony
// Before
var _s: (S | None) = None

// After
var _s: NullablePointer[S] = NullablePointer[S].none()
```

These programs are still valid:

- a tuple with a struct or bare element in a union, such as `((S, U8) | None)`
- an `iftype` that narrows a type parameter to a struct or a bare type
- a control-flow expression whose value the program discards

A control-flow expression whose branches have one struct type with two capabilities, neither a subtype of the other, is rejected too, even when each branch fits the declared type. The exception is an `iftype` whose value goes directly to a declared type, as described above. For example, this `if` is rejected:

```pony
fun f(c: Bool, r: S ref, v: S val): S box =>
  if c then r else v end
  // Error: this expression's value would have the type (S ref^ | S val^),
  // and a struct can't be a member of a union type
```

## Fix garbage collection of a NullablePointer element of a tuple in a union

When a union held a tuple with a `NullablePointer[S]` element, the garbage collector didn't trace the struct that the `NullablePointer` points to. It could free the struct and the objects that the struct references while the program could still reach them. A later read could then see data from other allocations that reused that memory.

```pony
struct S
  var s: String ref = String .> append("hello")

actor Main
  var _held: ((NullablePointer[S] ref, U32) | None) = None

  new create(env: Env) =>
    // The GC didn't trace the S, so it could free the S and its String.
    _held = (NullablePointer[S](S), U32(7))
```

The garbage collector now traces the struct when the `NullablePointer` isn't null.

## Fix `is` and calls through a union for a value that reached an interface through another type

A program could compile and then run the wrong method through a union, or get `false` from `is` for the same object. This happened when a value of a class reached an interface, or a union that has an interface as a member, through another type, and one of the class's methods returns the class with new type arguments:

```pony
primitive P1
class W[X]

interface I
  fun f(): I
  fun o(): U32

interface J
  fun z(): None
  fun o(): U32

trait A
  fun f(): A
  fun o(): U32

class Q[X] is A
  let _n: U32
  new create(n: U32) => _n = n
  fun f(): Q[W[X]] => Q[W[X]](_n + 1)
  fun o(): U32 => _n

class K
  fun z(): None => None
  fun o(): U32 => 99

actor Main
  new create(env: Env) =>
    let q = Q[P1](7)
    let a: A = q
    let x: (I | J) = a
    let k: (I | J) = K
    let i: I = a
    env.out.print("o " + x.o().string())
    env.out.print("same " + (q is i).string())
```

This printed `o 99`, the result of `K`'s `o`, and `same false`. A call through the union could also run another method or crash, depending on the program. It now prints `o 7` and `same true`.

## Fix scheduler timing on Windows on ARM64

On Windows on ARM64, the runtime's time thresholds were 40 to 100 times too long, depending on the machine. By default, a scheduler thread with no work stayed awake for about 80 to 200 ms before it suspended, instead of 2 ms. The cycle detector ran every 8 to 20 seconds instead of every 200 ms, so actors in a garbage cycle were collected much later. A program with no work left could take up to 200 ms longer to exit, and an idle scheduler thread that never suspends, such as the first one, kept checking for work for 40 to 100 seconds before it started to sleep between checks, instead of about one second. `--ponysuspendthreshold`, `--ponycdinterval` and `--ponyprintstatsinterval` had the same error. These times now match the other ARM64 platforms.

## Fix rejection of constructors that return or raise an error on every path

The compiler rejected a constructor whose body returns or raises an error on every path, even when every path that returns defines every field. It reported `field left undefined in constructor`:

```pony
class D
  let x: U8

  new create(c: Bool) =>
    if c then
      x = 1
      return
    else
      x = 2
      return
    end
```

The same happened for a partial constructor whose body only raises an error, such as `new create() ? => error`. These constructors now compile. A `return` that leaves a field undefined is still an error.

Two related failures are fixed too. A partial constructor of a primitive or a struct whose every path returns or raises an error failed to compile with `Terminator found in the middle of a basic block`. A partial function or constructor whose body returns on every path and can't raise an error crashed the compiler instead of reporting that its signature is marked as partial.

## Fix control-flow expressions that choose between bare lambdas

When each branch of an `if`, `ifdef`, `iftype`, `match`, `while`, `for`, `repeat` or `try` was a bare lambda, the compiler gave the expression's value a union type, even when the bare lambdas had the same signature. A bare lambda can't be a member of a union. Calling the value compiled and then crashed at run time:

```pony
actor Main
  new create(env: Env) =>
    let r =
      (if env.args.size() > 1 then
        @{(n: U32): U32 => n + 1}
      else
        @{(n: U32): U32 => n + 2}
      end)(5)
    env.out.print(r.string())
```

Assigning the value to a variable without a declared type failed to compile with "right side must be a subtype of left side":

```pony
let f = if c then @{(n: U32): U32 => n + 1} else @{(n: U32): U32 => n + 2} end
```

When the branches are bare lambdas with the same signature, the value now has the bare lambda type of that signature, here `@{(U32): U32}`. Both programs compile and run. A branch can also be a variable that holds a bare lambda or has a bare lambda type.

When the branches have different bare lambda types and every branch fits the declared type of the variable, parameter or result that takes the value, the value has that type. That includes a parameter of an FFI function. If nothing declares a type that every branch fits and the program uses the value, the compiler now reports "the branches of this expression have different bare lambda types":

```pony
// Error: the branches of this expression have different bare lambda types
let f = if c then @{(n: U32): U32 => n} else @{(n: U64): U64 => n} end
```

Some places that take a value don't declare a type for it, for example an operand of `is` or `isnt` and an assignment to `_`. A value whose branches have different bare lambda types compiled in those places before, by mistake: a union of bare lambdas isn't a type a value can have. It's now the same error:

```pony
// Error: the branches of this expression have different bare lambda types
_ = if c then @{(n: U32): U32 => n} else @{(n: U64): U64 => n} end
```

## Reject partial bare functions, bare lambdas, bare lambda types, and `addressof` of a partial method

A bare function (`fun @f()`), a bare lambda (`@{() => ...}`) and a bare lambda type (`@{()}`) use the C calling convention. That calling convention has no way to return a Pony error, so none of them can be partial. The compiler accepted `?` on all three. A program that used one could crash the compiler. If it compiled, an error that left the bare function aborted the program, even when the call was inside a `try`:

```pony
primitive P
  fun @f(): U8 ? => error

actor Main
  new create(env: Env) =>
    try
      P.f()?
    else
      env.out.print("caught")
    end
```

This program compiled, then aborted instead of printing `caught`. It is now a compile error: "a bare method cannot be partial". A partial bare lambda and a partial bare lambda type get the errors "a bare lambda cannot be partial" and "a bare lambda type cannot be partial".

A bare function or bare lambda must handle every error inside its body. When it doesn't, the error is now "a bare method must handle any potential error". To report a failure to the caller, return a value that stands for it.

Before:

```pony
primitive P
  fun @digit(n: U8): U8 ? =>
    if n > 9 then error end
    n
```

After:

```pony
primitive P
  fun @digit(n: U8): I32 =>
    if n > 9 then -1 else n.i32() end
```

`addressof` of a method gives a C function pointer, so it has the same limit. The compiler accepted `addressof` of a partial method and gave the pointer a type that isn't partial. The C code that calls the pointer can't receive a Pony error. This is now a compile error: "can't take the address of a partial method". Take the address of a method that handles the error instead.

Before:

```pony
use @take_callback[None](f: @{(P)})

primitive P
  fun f() ? => error

actor Main
  new create(env: Env) =>
    @take_callback(addressof P.f)
```

After:

```pony
use @take_callback[None](f: @{(P)})

primitive P
  fun f() ? => error
  fun f_or_ignore() => try f()? end

actor Main
  new create(env: Env) =>
    @take_callback(addressof P.f_or_ignore)
```

`addressof` checks the same method signature that a call checks. When a method has an `iftype` specialization that is not decided where `addressof` is written, that signature is the default method's. If the default method is partial, `addressof` is rejected even when the specialization is not partial.
## Reject a default argument that can raise an error

A default argument can no longer raise an error. The compiler accepted a default argument such as `Q()?`. A call that left the argument out could then raise an error with no `?` on the call to show it, and the method that made the call had to be partial or handle the error. A partial application of such a method crashed the compiler:

```pony
primitive Q
  fun apply(): U8 ? => error

primitive P
  fun f(a: U8 = Q()?): U8 => a

actor Main
  new create(env: Env) =>
    let g = P~f()
    env.out.print(g().string())
```

The declaration of `f` is now a compile error: "a default argument can't raise an error". It is an error even when every call passes the argument. A default argument can still call a partial method when it handles the error itself.

Before:

```pony
primitive P
  fun f(a: U8 = Q()?): U8 => a
```

After:

```pony
primitive P
  fun f(a: U8 = try Q()? else 0 end): U8 => a
```

After you wrap the default argument in `try`, some callers no longer raise an error. A method that was partial only because of the default argument must drop its `?`. A `try` that had no other error must go. The compiler reports each one: "function signature is marked as partial but the function body cannot raise an error" or "try expression never results in an error". It does not report a method with a body in a trait or interface; that method can keep its `?`.

When no value makes sense as a fallback, remove the default argument. Each caller then passes the value and writes the `?` itself, for example `P.f(Q()?)`, and keeps its `?` or `try`.

A partial lambda, or an object literal with a partial method, is still a valid default argument. The error is raised when the lambda or method is called, not when the default argument is evaluated.

## Fix CompileSession leaking its compilation state when it is never disposed

A `CompileSession` in the `pony_compiler` library freed its compilation state only in `dispose()`. A session that was garbage collected without a call to `dispose()` leaked that state. In a test that made 2000 sessions whose compiles failed before they loaded any source, and disposed none of them, the process used about 22 MB more memory than the same test with `dispose()`.

A session now frees its compilation state when it is garbage collected. `dispose()` still frees the state at once, and it is still the way to free it at a known time. The compilation state is memory the garbage collector doesn't track. Its size doesn't make a collection run sooner, so a session can be collected long after its last use.

## Fix bare calls to an object literal's inherited methods and synthesized `eq` and `ne`

A method in an object literal can call another method of the literal by its bare name. When the literal inherited that method from a trait or interface, the compiler treated the name as a variable to capture from the enclosing scope, and rejected the program:

```pony
trait T
  fun t_method(): U64 => 7

actor Main
  new create(env: Env) =>
    let o = object is T
      fun f(): U64 => t_method()
    end
    env.out.print(o.f().string())
```

```text
main.pony:7:23: cannot capture "t_method", variable not defined
```

If the enclosing scope had a variable with the same name, the compiler captured it, and then reported that the inherited method clashed with the captured field. If the literal was in a lambda in a constructor, and a field with the same name was not set yet, the compiler reported "can't use an undefined variable in an expression".

A fieldless object literal with no behaviours and no `ref`, `trn` or `iso` capability is a primitive, and it gets `eq` and `ne` methods. A bare `eq` or `ne` call in such a literal failed in the same way:

```pony
actor Main
  new create(env: Env) =>
    let o = object val
      fun f(): Bool => eq(this)
    end
    env.out.print(o.f().string())
```

```text
main.pony:4:24: cannot capture "eq", variable not defined
```

Both programs now compile. A bare call to an inherited method calls the literal's method, and so does a bare `eq` or `ne` in a literal that is a primitive. A bare `eq` or `ne` still captures a variable with that name from the enclosing scope. A literal that has fields or behaviours, or a `ref`, `trn` or `iso` capability, gets no synthesized `eq` or `ne`. A literal that captures a variable has a field for it. In a literal that gets no synthesized `eq` or `ne`, a bare `eq` or `ne` that names no method of the literal and no variable in the enclosing scope is still an error.

## Pick a Pony runtime built for the target's C library and ABI

When ponyc compiles a program, it merges the Pony runtime's bitcode (`libponyrt.bc`) into it. When the target had the build machine's architecture and OS but another C library, ARM float ABI, x86-64 ABI (x32 or 64-bit) or ARM architecture version, ponyc could merge the runtime bitcode built for the build machine.

For example, a build for `x86_64-unknown-linux-musl` on a glibc machine merged ponyc's own glibc runtime, and the link then failed with a long list of undefined symbols such as `lseek64` and `__isoc23_strtol`.

Now ponyc uses runtime bitcode only when it matches the target's C library, ARM float ABI and x86-64 ABI. On ARM, ponyc also skips bitcode whose code needs a newer ARM architecture version than the program's CPU, as `--cpu` or the target triple names it. When every `libponyrt.bc` for the target's architecture and OS is built for another C library or ABI, or needs a newer ARM architecture version, and ponyc finds no static runtime it can link for the target, ponyc reports an error. The error names each of those runtimes and why ponyc can't use it. Before, the link failed or the program didn't run correctly.

When ponyc links `libgcc`, it now prefers a GCC built for the target's C library and ABI, such as the one in a musl sysroot, over the build machine's newer GCC for another C library or ABI.

When ponyc has no runtime bitcode it can use, it links the static runtime (`libponyrt.a`), as a ponyc built with GCC does. ponyc no longer links a static runtime it knows is built for another target, such as its own glibc runtime in a build for `x86_64-unknown-linux-musl`. Before, the link failed with undefined symbols. Now ponyc links a runtime for the target from another directory it searches, such as a `use "path:..."`, `--path` or `PONYPATH` directory. On Linux, that directory also needs the target's crt objects unless its runtime is known to be built for the target. If ponyc finds none, it reports an error that names each runtime it skipped and why. BUILD.md describes the full rules.

A `libponyrt.bc` that an earlier ponyc release built on a musl host, such as Alpine, names glibc in its triple. ponyc now skips it for a musl target, and reports an error when no other runtime matches. For a glibc target, ponyc takes it for a glibc runtime. Rebuild that runtime with this release.

With no `--triple`, ponyc finds the target's C library by looking at the C library files in the standard library directories. ponyc used to treat the target as musl whenever it found no `libc.so.6`. Now ponyc treats the target as musl only when it finds musl's dynamic loader, such as `/lib/ld-musl-x86_64.so.1`, and no glibc `libc.so.6`. ponyc uses the result to choose the program's dynamic linker, the runtime it merges or links, the GCC it takes `libgcc` from, and the order of the C headers for C shims. ponyc now gets a different result on three kinds of host. On Alpine with `gcompat` installed, `libc.so.6` links to gcompat's glibc shim, and on older Alpine releases it links to musl itself. ponyc used to treat those hosts as glibc, and now treats them as musl, so programs use musl's dynamic linker. On a host where ponyc finds neither C library, such as NixOS outside a Nix shell, ponyc used to treat the host as musl, and now treats it as glibc, the C library that LLVM's default triple names.

## Reject type parameters that shadow an unused enclosing type parameter

A type parameter can't have the same name as an enclosing type parameter, or a name that differs from one only by case. The compiler didn't report this when the lambda type or literal that declares the inner type parameter didn't also use the enclosing one. This affected lambda types, including lambda types in a type parameter's constraint or default and in a type alias. It also affected lambda and object literals nested inside another literal. Programs like these used to compile:

```pony
class C[Foo]
  fun f(cb: {[FOO](FOO): FOO}) => None

class D[Foo]
  fun f() =>
    {() => {[FOO]() => None}}
```

Now they're rejected with the same error the compiler reports for any other type parameter that shadows an enclosing one:

```text
can't reuse name 'FOO'
    previous use of 'FOO' differs only by case
```

Every type parameter in a list counts as an enclosing type parameter for each default in that list, including the parameter being defaulted and the ones after it. So a lambda type in a default can't reuse any of their names. `class C[A = {[FOO](FOO): FOO}, Foo = U8]` is now rejected.

## Reject two package aliases for the same package that match or differ only by case

Two `use` package aliases in one file can't have the same name, or names that differ only by case. When both aliases named the same package, the compiler accepted the second one without an error and ignored it. A later reference to the second alias then failed with `can't find declaration`:

```pony
use foo = "collections"
use fOo = "collections"
```

Now the second `use` is rejected:

```text
can't reuse name 'fOo'
    previous use of 'fOo' differs only by case
```

For aliases of different packages, the note now shows the location of the earlier `use`. Before, it had no location.

## Fix wrong results from `%%` and `%%~` on signed integers

`%%` (`mod`) and `%%~` (`mod_unsafe`) on signed integers could give a wrong result when the dividend and the divisor had opposite signs and the divisor was large in magnitude. The result of the operation fits in the type, but an intermediate multiplication overflowed. `modc` and `mod_partial` use the same computation.

```pony
actor Main
  new create(env: Env) =>
    let x: I8 = 127
    let y: I8 = -100
    env.out.print((x %% y).string())
```

In a release build this printed `183`, which isn't an `I8` value. It now prints `-73`.

`%%~` is still undefined for a divisor of zero, and for the minimum value divided by `-1`, where the division overflows.

## Fix false "identity comparison with a new object" error on `Pointer` and `NullablePointer` constructors

The compiler rejected `is` and `isnt` when one side was a `Pointer` or `NullablePointer` constructor call, with the error "identity comparison with a new object will always be false". Identity on those types compares addresses, and their constructors don't create an object, so the comparison can be true. The compiler now accepts it:

```pony
actor Main
  new create(env: Env) =>
    let p = Pointer[U8]
    env.out.print((p is Pointer[U8]).string())
```

This program prints `true`.

## Fix `--triple` builds failing for short target triples such as `x86_64-linux-musl`

ponyc read the parts of a `--triple` value by position. A short triple such as `x86_64-linux-musl` leaves out the vendor, so ponyc took `linux` for the vendor and `musl` for the operating system, and treated the target as not Linux. When ponyc found a Pony runtime for the target in a `--path` or `PONYPATH` directory, the build stopped at the link step:

```
ponyc has no linker support for target x86_64-linux-musl
```

ponyc now normalizes the triple first, so `x86_64-linux-musl` means the same as `x86_64-unknown-linux-musl`. Messages that name the target show the normalized triple.

## End a local declared in a sub-expression where that sub-expression ends

A local declared in a sub-expression is now visible only in that sub-expression. Before, it stayed visible in the rest of the enclosing block.

A sub-expression is a parenthesized sequence, a call argument or a named argument, a tuple element, a field initialiser, the operand of a `match`, a sequence in a `match` value pattern, the iterator of a `for`, or the initialiser of a `with`. A sub-expression inside a default argument, a lambda's capture value or an object literal's field initialiser follows the same rule.

For example:

```pony
actor Main
  new create(env: Env) =>
    let y: U64 = (let x: U64 = 1; x + 1)
    env.out.print((x + y).string())
```

This compiled, and `x` was still in scope on the last line. It is now an error: `can't find declaration of 'x'`. The error also points at the declaration of `x`.

To keep using the local, declare it in the enclosing block:

```pony
actor Main
  new create(env: Env) =>
    let x: U64 = 1
    let y: U64 = x + 1
    env.out.print((x + y).string())
```

A local declared in a parenthesized condition is not visible in the body:

```pony
actor Main
  new create(env: Env) =>
    if (let n = env.args.size(); n > 1) then
      env.out.print(n.string())
    end
```

Before, this compiled. It is now an error: `can't find declaration of 'n'`. Remove the parentheses to keep `n` in scope for the `if`, or declare `n` before the `if`:

```pony
actor Main
  new create(env: Env) =>
    let n = env.args.size()
    if n > 1 then
      env.out.print(n.string())
    end
```

A parenthesized declaration with no value ends at the closing parenthesis too:

```pony
actor Main
  new create(env: Env) =>
    (var c: U8)
    c = 1
    env.out.print(c.string())
```

Before, this compiled. It is now an error: `can't find declaration of 'c'`. Without the later uses, `(var c: U8)` alone is also an error: `Local variable c is not assigned a value in all code paths`. Remove the parentheses:

```pony
actor Main
  new create(env: Env) =>
    var c: U8
    c = 1
    env.out.print(c.string())
```

The same applies to `(var a: U8, var b: U8)` with no assignment. Write `(var a: U8, var b: U8) = (1, 2)`.

A local declared in a sequence in a `match` value pattern is no longer visible in the guard or the body of the case:

```pony
match (U32(1), U32(2))
| (let k: U32 = 5; U32(1), U32(2)) if k == 5 => env.out.print(k.string())
end
```

Before, this compiled. It is now an error: `can't find declaration of 'k'`. Declare `k` before the `match`:

```pony
let k: U32 = 5
match (U32(1), U32(2))
| (U32(1), U32(2)) if k == 5 => env.out.print(k.string())
end
```

Tuple destructuring (`(let a, let b) = f()`), `match` pattern captures, `for` variables and `with` variables are unchanged: each still declares its name where it did before.

A `consume` or an assignment to an outer variable inside a sub-expression still takes effect after it.

Sub-expressions that are next to each other can now use the same name, and a name is free again once its sub-expression ends:

```pony
let a: U64 = (let t: U64 = 1; t) + (let t: U64 = 2; t)
let t: U64 = a
```

Before, this failed with `can't reuse name 't'`.

A local declared in a field initialiser of a class, actor or struct is no longer visible in a later initialiser or in a constructor:

```pony
class Counter
  let start: U64 = (let x: U64 = 10; x * 2)
  let next: U64 = x + 1

  new create() =>
    None
```

Before, this compiled. It is now an error: `can't find declaration of 'x'`. Give the value its own field, or compute it again:

```pony
class Counter
  let base: U64 = 10
  let start: U64 = base * 2
  let next: U64 = base + 1

  new create() =>
    None
```

A field initialiser is its own scope and isn't nested in a constructor, so a constructor can use a name that an initialiser declares:

```pony
class Counter
  let start: U64 = (let x: U64 = 10; x * 2)

  new create(x: U64) =>
    None
```

Before, this failed with `can't reuse name 'x'`.

## Allow `digestof` on any expression

`digestof` accepted only a field, a local, a parameter, a tuple element or `this`. Any other operand was an error, "can only get the digest of a field, local, parameter or this", and the way around it was to bind the value to a local first. `digestof` now takes any expression that has a value:

```pony
class Cell
  new ref create() => None
  fun get(): Cell box => this

actor Main
  new create(env: Env) =>
    let c = Cell
    let d1 = digestof c.get()
    let d2 = digestof (U64(1), U64(2))
```

The operand parses like the operand of `not`. An operand that starts with `try`, `match`, `recover`, `consume`, `repeat`, `with`, `ifdef` or `iftype` needs parentheses: `digestof (try f()? else x end)`.

A literal in the operand needs a type, because `digestof` doesn't give it one. `digestof 1` is an error, and `digestof U64(1)` isn't.

## Fix names in a program clashing with parameters of methods the compiler adds

The compiler adds some methods that a program doesn't write: `eq` and `ne` on a primitive, `runtime_override_defaults` on `Main`, and the `apply` method of a lambda type such as `{(U8): None}`. Their parameters had ordinary names: `that`, `rto`, and `p1`, `p2` and so on. A name that matched one of these names, or differed from it only by case, made the compiler reject the program. The name could be a member of the primitive or of `Main`, or a `use` alias in the same file. These programs used to be rejected:

```pony
primitive P
  fun tHat(): U8 => 1   // can't reuse name 'that'
```

```pony
use p1 = "collections"

class C
  fun f(cb: {(U8): None}) => None   // can't reuse name 'p1'
```

Now these parameters have names that a program can't write, so they can't clash with a name in a program. Documentation, hover, signature help, the agent server and C export headers still show them as `that`, `rto`, `p1` and so on.

A program can no longer pass these parameters by name, including in a partial application. Pass the argument by position instead:

```pony
// Before
P.eq(where that = P)
cb(where p1 = 1)

// After
P.eq(P)
cb(1)
```

The compiler now rejects a call that passes one of these parameters by name with this error:

```text
'that' can't be passed by name to this method; pass it by position
```

## Fix `--immerr` dropping `Info:` lines, and a `^` line read from past the source line shown

With `--immerr`, `ponyc` prints each error when it finds it. For many errors, it printed the error and dropped the `Info:` lines that follow it. For this program:

```pony
actor Main
  new create(env: Env) =>
    let x: U8 = 1
    let x: U8 = 2
```

`ponyc` without `--immerr` prints:

```
Error:
main.pony:4:9: can't reuse name 'x'
    let x: U8 = 2
        ^
    Info:
    main.pony:3:5: previous use of 'x'
        let x: U8 = 1
        ^
```

`ponyc --immerr` printed only the first four lines. It now prints all of them.

This change also fixes the `^` line of an error, with or without `--immerr`. An error shows its source line with a `^` under the position. `ponyc` shows at most the first 1023 bytes of a line, and it stops at a NUL byte. When the position was more than one column past the text that it showed, `ponyc` read memory past the end of that text to place the `^`. It now prints no `^` line for such an error. The `file:line:column` of the error is unchanged.

## Fix a partial method being rejected when it calls another method of its own method group

A partial method has to be able to raise an error, and a call back to the method itself doesn't count. The compiler treated every call to a method group as a call to the group's default method. So a default method that called one of its own `iftype` specializations was rejected, though the specialization raises an error:

```pony
primitive P
  fun f[T: Any val](): U8 ? => f[U8]()?
  fun f[T: Any val](): U8 iftype T <: U8 ? => error
```

```text
function signature is marked as partial but the function body cannot raise an error
only source of partiality is a recursive call to this method
```

A call to a method group now counts as a call to the method itself only when the call can run no other method of the group. The program above compiles.

The compiler now also rejects the program below. The specialization's only source of errors is a call that runs that same specialization, so it can never raise an error. That program compiled before. Give the method another source of errors, or remove the `?`:

```pony
primitive P
  fun f[T: Any val](): U8 ? => error
  fun f[T: Any val](): U8 iftype T <: U8 ? => f[U8]()?
```

## Fix a field read through a parenthesised receiver being rejected inside `recover`

Inside a `recover` expression, you can read a sendable field of a non-sendable object from outside the expression. `ponyc` rejected the read when the receiver was in parentheses:

```pony
class C
  let _i: I32 = 0

  fun box a(x: C box): I32 => recover val x._i end
  fun box b(x: C box): I32 => recover val (x)._i end
```

`a` compiles. `b` failed with `can't read a field through C tag`, and so did `(this)._i` and the same read through a parenthesised local. Parentheses around the receiver of a field read no longer change the result: `b` compiles too. The same goes for a tuple from outside the expression: with `t: (C box, I32)`, `(t)._2` and `(t)._1._i` failed and now compile.

The rules for the read are the same as without parentheses. Reading a non-sendable field of a non-sendable object from outside the `recover` expression is still an error, and so is assigning to a field of one.

## Fix a variable assigned before a loop's only exit being reported as undefined after the loop

When a loop's body doesn't reach its end and the loop's `else` clause ends with a jump such as `return` or `error`, a `break` with a value is the only way past the loop. The compiler rejected a read, after the loop, of a variable that every such `break` assigns first:

```pony
actor Main
  new create(env: Env) =>
    let c = env.args.size() > 0
    var y: String
    let r = while c do
      y = "x"
      break USize(0)
    else
      return
    end
    env.out.print(y)
```

```
main.pony:11:19: can't use an undefined variable in an expression
```

This program now compiles. The same holds for a `for` or `repeat` loop whose body doesn't reach its end and whose `else` clause ends with a jump, and for a consumed variable that is assigned again before each `break`. A variable that some `break` with a value doesn't assign first is still reported as undefined.

## Evaluate `with` initialisers left to right

When a `with` block had more than one initialiser, those expressions ran right to left instead of left to right, and the compiler checked consumed and undefined variables in that same reversed order.

Initialiser expressions in a `with` block now run left to right, in the order they are written, and the compiler checks them in that same order. Calls to `dispose()` on block exit still run in reverse written order.

For example, in this program:

```pony
class D
  let _out: OutStream
  let _n: String

  new create(out: OutStream, n: String) =>
    _out = out
    _n = n
    _out.print("make " + _n)

  fun dispose() =>
    _out.print("dispose " + _n)

actor Main
  new create(env: Env) =>
    with a = D(env.out, "1"), b = D(env.out, "2"), c = D(env.out, "3") do
      env.out.print("body")
    end
```

Previously, this printed `make 3`, `make 2`, `make 1`, `body`, `dispose 3`, `dispose 2`, `dispose 1`. It now prints `make 1`, `make 2`, `make 3`, `body`, `dispose 3`, `dispose 2`, `dispose 1`.

Code that relied on reverse order for runtime side effects still compiles and now runs left to right. Code that relied on reverse order for compile-time variable checks, such as consuming a variable in an earlier initialiser and reading it in a later one, now fails to compile:

```pony
// Previously compiled, now fails to compile:
with a = take(consume x), b = peek(x) do
  None
end

// Reorder the bindings so the read comes before the consume:
with b = peek(x), a = take(consume x) do
  None
end
```

Reordering `with` bindings also reverses their `dispose()` order. When the original disposal order matters, evaluate the expression that must run first into a `let` before the `with` block instead of swapping bindings:

```pony
let b' = peek(x)
with a = take(consume x), b = b' do
  None
end
```

## Reject non-sendable parameters in iso, trn, and val struct constructors

Every parameter of a `new iso`, `new trn`, or `new val` constructor on a `struct` must be sendable (`iso`, `val`, `tag`, `#send`, or `#share`), as on a `class`. Before, `ponyc` accepted non-sendable parameters on those `struct` constructors. Code could store a `ref` value in a field of a `val` struct, read that field back as `val`, and mutate the value through the original `ref` alias:

```pony
struct S
  let arr: Array[U8] ref
  new val create(a: Array[U8] ref) => arr = a

actor Main
  new create(env: Env) =>
    let a: Array[U8] ref = [1]
    let s: S val = S.create(a)
    let v: Array[U8] val = s.arr
    a.push(2)
```

`ponyc` now rejects non-sendable parameters on `iso`, `trn`, and `val` `struct` constructors with `this parameter must be sendable (iso, val or tag)`.

To update affected code, make the parameter sendable (`iso`, `val`, `tag`, `#send`, or `#share`):

```pony
struct S
  let arr: Array[U8] val
  new val create(a: Array[U8] val) => arr = a
```

Or use a `ref`, `box`, or `tag` constructor (`ref` is the default when no capability is written):

```pony
struct S
  let arr: Array[U8] ref
  new create(a: Array[U8] ref) => arr = a
```

## Fix `--triple` builds failing on a musl host for the host's own target

On a musl Linux host such as Alpine, passing the host's own target to `--triple` failed:

```
$ ponyc --triple x86_64-unknown-linux-musl
Error:
cross-compiling for x86_64-unknown-linux-musl requires --sysroot=<path>
  Searched: /usr/x86_64-linux-musl/, /usr/local/x86_64-linux-musl/,
           /usr/x86_64-linux-musl/libc/, /usr/local/x86_64-linux-musl/libc/
  Install a cross-toolchain or specify --sysroot explicitly.
```

`ponyc` treated the host's own musl target as a cross build and required a cross toolchain. The same build with no `--triple` worked. On a musl host, `--triple` with the host's own target is now a native build.

If you passed `--sysroot` to get past this error, `ponyc` built for the target's default CPU. That build is now a native build, so with no `--cpu` it's for the build machine's CPU. Pass `--cpu`, such as `--cpu=x86-64`, when the program has to run on other machines.

## Check tuple assignment targets left to right

At runtime, a tuple assignment such as `(y, steal(consume y).f) = (new_y, 1)` evaluates and assigns targets left to right: `y` receives `new_y`, and `steal(consume y)` then consumes `y`. Previously, the compiler checked all left-hand targets before recording any of their assignments, and counted a target anywhere in the tuple as reassigning a `consume` in any other target. As a result, `y` remained usable after the tuple assignment even though `steal(consume y)` had already consumed it, allowing two `iso` references to the same object.

The compiler now checks tuple assignment targets from left to right, matching runtime evaluation order. A local variable consumed inside a left-hand target is usable after the tuple assignment only when a later target in the tuple reassigns it; consuming a field on the left-hand side remains a compile error. When an earlier target in a tuple assignment defines an explicitly typed or previously declared local variable, reassigns a consumed variable, or initializes a field in a constructor, a later target in the same tuple assignment can read it.

Code that assigned a variable in an earlier tuple target, consumed it in a later target, and then read it afterwards previously compiled and now fails to compile:

```pony
// Previously compiled unsafely, now fails to compile:
(y, steal(consume y).f) = (recover String end, 1)
let s: String tag = y

// Reorder the targets to consume y before reassigning it:
(steal(consume y).f, y) = (1, recover String end)
let s: String tag = y
```

## Evaluate call arguments, defaults, and partial applications in defined order

Compiled programs previously evaluated several parts of calls and partial applications out of order:

- `where` named arguments ran in parameter order instead of written order.
- Omitted default arguments ran before the receiver instead of after the receiver.
- Partial applications captured the receiver before bound arguments instead of after them.
- Receiver expressions on partial applications of bare methods did not run, discarding their side effects.

Calls (method calls, constructors, `.>` chains, and index updates) now evaluate in this order: positional arguments left to right, `where` named arguments in written order, the receiver, and omitted default arguments in parameter order. In a constructor call, omitted default arguments run after receiver side effects and before field initializers and the constructor body.

A partial application now evaluates and captures bound arguments in written order before the receiver. A partial application of a bare method on a receiver expression (such as `make_target()~bare_add()`) now evaluates the receiver expression before producing the bare lambda, so a partial receiver expression (such as `make_target()?~bare_add()`) now requires error handling.

For example, with `fun f(a: U32 = P.def_a(), b: U32 = 2, c: U32 = 3)`:

```pony
// Previously ran: P.def_a(), arg_b(), arg_c(), make_target()
// Now runs:       arg_c(), arg_b(), make_target(), P.def_a()
make_target().f(where c = arg_c(), b = arg_b())

// Previously ran: make_target(), arg_b(), arg_c()
// Now runs:       arg_c(), arg_b(), make_target()
let fn = make_target()~f(where c = arg_c(), b = arg_b())
```

Programs that rely on the previous order of side effects in `where` arguments, default arguments, or partial-application receivers still compile and now run in the defined order.

## Fix variable state tracking for `repeat` loop breaks and `else` clauses

When a `repeat` loop body ended with a `break` without a value, the compiler ignored variable state changes in the loop's `else` clause. A variable consumed in the `else` clause stayed usable after the loop even though `break` without a value runs the `else` clause:

```pony
actor Main
  new create(env: Env) =>
    let c = env.args.size() > 5
    var x: String iso = recover String end
    var y: String
    repeat
      y = "x"
      break
    until c else
      let q = consume x
      None
    end
    env.out.print(x.size().string())
```

The compiler now rejects this program because `x` is consumed on the path through the `else` clause. A variable defined in the `else` clause is now accepted after the loop when every other exit past the loop also defines it. When no reachable `continue` exists, a variable defined before every `break` without a value is now accepted in the `else` clause, and after the loop when every other exit also defines it.

When a `repeat` loop's only reachable exits are `break` expressions with values and nothing reaches the `else` clause (no reachable `continue` and no reachable `break` without a value), the compiler no longer treats the unreachable `else` clause as a path past the loop. A variable defined before every such `break` is now accepted after the loop:

```pony
actor Main
  new create(env: Env) =>
    let c = env.args.size() > 0
    var y: String
    let r = repeat
      if c then y = "x"; break USize(0) else return end
    until true end
    env.out.print(y)
```

When a `repeat` loop's body never falls through and has no `continue`, its `until` condition is statically unreachable. A `break` or `continue` in that condition no longer prevents the compiler from reporting `unreachable code` after the loop or widens the loop's type. An untyped literal in a `break` there is now rejected with `could not infer literal type, no valid types found`.

## Reject assigning an unconsumed `trn` to a `trn` receiver's field whose type is not safe to write

`ponyc` compiled assignments of an unconsumed `trn` value into a `trn` receiver's field whose declared type is not safe to write (such as a `box` field). A program could then recover the receiver to `val` and mutate that `val` field through the original `trn` reference:

```pony
class Boxed
  var f: String box = ""

actor Main
  new create(env: Env) =>
    let i: Boxed trn = recover trn Boxed end
    let t: String trn = recover trn String .> append("orig") end
    i.f = t
    let v: Boxed val = consume i
    t.append("-mutated") // mutated v.f, a String val
```

`ponyc` now rejects `i.f = t` with `not safe to write right side to left side`, because aliasing an unconsumed `trn` produces `box`, which is not safe to write into a `trn` receiver. Consume the value when moving it into the field:

```pony
i.f = consume t
```

The same rule applies when the right-hand side is a viewpoint-adapted `->` type whose aliased capability is not safe to write into the receiver (such as an unconsumed `trn->ref` field read `a.b` written into a `trn` receiver, or `trn^->trn` written into an `iso` receiver). For a field read through a `trn` container, consuming the container as `(consume a).b` remains valid for a `trn` receiver; for a `trn->trn` binding `x`, `consume x` remains valid for a `trn` receiver.

During automatic recovery of method calls and constructor calls, `ponyc` now rejects viewpoint-adapted arguments whose aliased capability is not safe to write into the receiver or constructed object (such as a `trn^->trn` argument for an `iso` receiver or constructed object, or an unconsumed `trn->ref` argument for a `trn` receiver or constructed object). During automatic recovery of `addressof` method references, `ponyc` now accepts `trn` and `trn->trn` parameters on a `trn` receiver. `ponyc` also now preserves `^` for `iso->iso^` and `trn->trn^` viewpoint adaptation, and rejects arrow types that can yield `iso^` or `trn^` from an ephemeral left side (such as `A^->B` or `A->B^->X`) as parameter, local, or field types.

The `right side type:` note on `not safe to write right side to left side` errors now points at the right-hand side expression and shows the right-hand side's type instead of the target field's ephemeral type (such as `Foo ref^`).

## Evaluate tuple patterns left to right in match expressions

When a `match` expression had a tuple pattern whose later element could not match a concrete type, the compiler previously skipped the entire case and did not evaluate earlier elements. This happened in generic methods and when matching a call whose concrete method returned a narrower type.

Pony now checks whether the matched value is a tuple with the expected number of elements, then evaluates tuple pattern elements from left to right until the first mismatch. Earlier element expressions now run before a later element fails to match, so their side effects occur.

## Fix definite assignment check when a branch assigns and consumes a local

When an uninitialized `var` local was assigned and consumed in only some branches of an `if`, `ifdef`, `iftype`, `match`, `while`, `repeat`, or `try` expression, `ponyc` recorded it as consumed instead of unassigned after the expression. As a result, the definite assignment check passed even though the variable was not assigned on all code paths.

`ponyc` now rejects programs that assign and consume an uninitialized `var` local on only some paths without assigning it on the other paths or after the expression. For example, this program now fails to compile with `Local variable k is not assigned a value in all code paths`:

```pony
class iso K

primitive Sink
  fun apply(k: K iso) => None

actor Main
  new create(env: Env) =>
    var k: K iso
    if env.args.size() > 1 then
      k = K
      Sink(consume k)
    end
```

To fix affected code, declare the variable inside the branch that uses it, initialize it at declaration, or assign it on every path.

## Fix automatic constructor recovery accepting non-constructor expressions

Automatic constructor recovery now applies only to direct constructor calls, parenthesized constructor calls, and object or lambda literals.

Previously, when a multi-statement sequence or compound expression started with a constructor call whose arguments were safe to auto-recover (such as the first statement of a sequence, the condition of an `if`, the matched value of a `match`, or the receiver of a field access), the compiler lifted the capability of the entire enclosing expression to `iso`, `trn`, or `val`. Because the compiler lifted that capability, a program could alias an existing `ref` value as `iso`, `trn`, or `val` and mutate the value through the original reference:

```pony
actor Main
  new create(env: Env) =>
    let a: Array[U8] ref = [1]
    let v: Array[U8] val = (String.create(); a)
    a.push(2) // previously mutated `v`
```

Multi-statement sequences, `try`, `if`, `match`, `while`, `repeat`, `as`, tuple element reads, and field accesses on constructors are no longer automatically recovered. Wrap compound expressions that produce isolated values in an explicit `recover ... end` block instead.

## Restrict capabilities of destructive reads of `ref` and `trn` fields through `iso` and `trn` receivers

Previously, destructively reading a `ref` or `trn` field through a non-ephemeral `iso` or `trn` receiver (either from the result of a field assignment such as `let old = (p.a = new_val)` or via `consume p.a`) produced an ephemeral `iso^` or `trn^` reference even when another field of the same receiver still aliased that value. Converting the enclosing receiver to `val` then left both a `val` reference and a mutable `iso` or `trn` reference pointing to the same object, breaking reference capability safety.

For destructive field reads through non-ephemeral `iso` and `trn` receivers, reading a `trn` field now yields `val` (for both `iso` and `trn` receivers), and reading a `ref` field now yields `tag` (for `iso`) or `box` (for `trn`). Concrete `iso`, `val`, `box`, and `tag` fields, generic `#send` and `#share` fields, and destructive reads through `ref` receivers or ephemeral `iso^` and `trn^` receivers yield the same capabilities as before.

Inside generic code, `#read` fields yield `tag` through `iso` and `box` through `trn`, while `#alias` and `#any` fields adapt to `tag` through both `iso` and `trn` (preserving `val` when matched or narrowed to `val`, and `box` through `trn` when narrowed to `ref`, `trn`, or `box`). Concrete instantiations such as `Box[String iso] iso` still have concrete `iso` fields and yield `iso^`. Viewpoint-adapted (`->`) generic fields keep their capability when every possible capability is `val` or `tag`, map `trn` to `val` when every possible capability is `trn`, `val`, or `tag`, and yield an ephemeral capability when every possible capability is `iso`, `val`, or `tag` (with at least one `iso`), every left side is a single non-ephemeral origin, and the right side is `iso` or `#send`; other viewpoint-adapted generic fields adapt through `iso->(box->T)` (for `iso`) or `box->T` (for `trn`) so they never yield mutable capabilities.

Before:

```pony
class Pair
  var a: String ref
  var b: String ref
  new create() =>
    let s = String .> append("hello")
    a = s
    b = s

actor Main
  new create(env: Env) =>
    let p: Pair iso = recover iso Pair end
    // Previously compiled even though p.b still aliased s; now rejected:
    let old: String iso = (p.a = recover iso String end)
```

After:

```pony
actor Main
  new create(env: Env) =>
    let p: Pair iso = recover iso Pair end

    // Accept the adapted capability (tag for ref fields of an iso receiver):
    let old_tag: String tag = (p.a = recover iso String end)

    // Or consume the receiver first so no alias to p.b remains, yielding iso^:
    let old_iso: String iso = ((consume p).a = recover iso String end)
```

## Check tuple and parenthesized field assignments against declared field types

Previously, when a program assigned to a field inside a tuple destructuring (such as `(i.f, _) = (tg, "")`) or parentheses (such as `(i.f) = tg`), the compiler checked the right-hand side against the viewpoint-adapted field type instead of the field's declared type. For an `iso` receiver with a `box` field, viewpoint adaptation widened `box` to `tag`, so the compiler allowed writing a `tag` value into a `box` field and later reading it through a `box` reference after converting the receiver to `ref`.

The compiler now checks tuple and parenthesized field assignments against the field's declared type, matching direct field assignment (`i.f = tg`). As a result, the compiler also rejects parenthesized field assignments where a `new ref` constructor call previously auto-recovered through the viewpoint-adapted type of a `box`, `ref`, or `trn` field on an `iso` or `trn` receiver (such as `(i.fr) = Item`), matching direct field assignment.

Before:

```pony
class Boxed
  var f: String box = ""

actor Main
  fun bad(i: Boxed iso, tg: String tag): USize =>
    // Previously compiled even though i.f is String box; now rejected:
    (i.f, _) = (tg, "")
    let r: Boxed ref = consume i
    r.f.size()

  new create(env: Env) =>
    None
```

After:

```pony
class Boxed
  var f: String box = ""

actor Main
  fun ok(i: Boxed iso, v: String val): USize =>
    // Assign a sendable subtype of String box (such as String val):
    (i.f, _) = (v, "")
    let r: Boxed ref = consume i
    r.f.size()

  new create(env: Env) =>
    None
```

For parenthesized field assignments with a `new ref` constructor call on `iso` or `trn` receivers, recover the constructor explicitly:

Before:

```pony
class Item
  new ref create() => None

class Boxed
  var fr: Item ref = Item

actor Main
  fun bad(i: Boxed iso) =>
    // Previously compiled via viewpoint adaptation; now rejected like i.fr = Item:
    (i.fr) = Item

  new create(env: Env) =>
    None
```

After:

```pony
class Item
  new ref create() => None

class Boxed
  var fr: Item ref = Item

actor Main
  fun ok(i: Boxed iso) =>
    (i.fr) = recover iso Item end

  new create(env: Env) =>
    None
```

## Fix `is` and `isnt` on bare lambda values

`is` gave `false` for two bare lambda values when the program had no bare lambda literal of their type, even when both were the same value. `isnt` gave `true`. A program gets such values without a literal when an FFI call returns a function pointer:

```pony
use @get_callback[@{(U32): U32}]()

actor Main
  new create(env: Env) =>
    let f: @{(U32): U32} = @get_callback()
    env.out.print((f is f).string())
```

This program printed `false`. It now prints `true`. The same error affected tuples with a bare lambda element, and code that compares such values with `is` for you, like `Array.contains` and `Array.find`.

`is` on two bare lambda values now always compares the function addresses, also when the two values have different bare lambda types.

Comparing a tuple with a value of a bare lambda type crashed the program:

```pony
let f: @{(): I32} = @{(): I32 => 1}
let pair: (U8, U8) = (1, 2)
f is pair
```

The comparison now gives `false`.

## Reject local assignment and conflicting constructor calls in an initialiser

Previously, the compiler crashed when compiling an assignment to a `var` local variable inside its own initialiser, or compiled the assignment in unreachable code or a constructor receiver. The compiler now rejects assignments to `var` and `let` local variables inside their own initialisers with `can't assign to a local variable inside its own initialiser`.

Previously, the compiler accepted a constructor call on a local variable inside its own initialiser even when a nested scope in that initialiser redeclared the same name (or a name that differs only by case). The compiler now rejects this call so the local name refers to one declaration in the initialiser.

Before this change, you could write:

```pony
let c: C = (if cond then let c: U8 = 1 end; c.create())
```

Use the type name directly instead of the local variable name:

```pony
let c: C = (if cond then let c: U8 = 1 end; C.create())
```

For a local assignment inside its own initialiser, move the assignment out of the initialiser. Before:

```pony
var x: U8 = (x = 1; x + 2)
```

After:

```pony
var x: U8 = 1
x = x + 2
```

Calling a constructor on a local variable (`let x: Array[U8] = x.create()`) stays valid when no nested scope in the initialiser redeclares `x`.

## Fix compiler crash when a generic iftype branch jumps away

Previously, the compiler could crash with a segmentation fault or fail LLVM IR verification when instantiating a generic method or type whose `iftype` expression jumped away (with `return`, `break`, `continue`, or `error`) on the selected branch while another branch produced a value. That crash affected `if`, `while`, and `repeat` conditions and branches; `match` scrutinees, patterns, and guards; `try` `then` clauses and `with` blocks; `return` and `break` operands; unary operators (`not`, `-`), identity comparisons (`is`, `isnt`), and `digestof`; field, tuple, and `addressof` targets; method and FFI call receivers and arguments; and constructors and actor behaviors.

For example, the following program now compiles and runs instead of crashing the compiler:

```pony
actor Main
  fun f[A](): USize =>
    if (iftype A <: U32 then return USize(2) else true end) then
      USize(0)
    else
      USize(1)
    end

  new create(env: Env) =>
    f[U32]()
```

## Fix definite assignment for `var` locals assigned on the right-hand side of `and` or `or`

Previously, `ponyc` accepted programs that assigned an uninitialized `var` local on the right-hand side of a short-circuiting `and` or `or` expression without assigning the variable on every path through its scope. `ponyc` also accepted these programs when the right-hand side consumed the variable after assigning it.

`ponyc` now rejects such programs. For example, both of the following fail to compile with `Local variable k is not assigned a value in all code paths`:

```pony
actor Main
  new create(env: Env) =>
    var k: U8
    let b = (env.args.size() > 1) and (k = 1; true)
```

```pony
class iso K

primitive Sink
  fun apply(k: K iso) => None

actor Main
  new create(env: Env) =>
    var k: K iso
    let b = (env.args.size() > 1) and (k = K; Sink(consume k); true)
```

To fix affected code, declare the variable inside the right-hand side that uses it, initialize it at declaration, or assign it on every path through its scope.

## Fix `is` and `isnt` on tuples with a bare lambda element

`is` and `isnt` crashed the program or gave the wrong result when an operand was a tuple with a bare lambda element, the type of that operand was a union, and the other operand had a tuple or a `Pointer[None]` in the place of the bare lambda:

```pony
let f: @{(): I32} = @{(): I32 => 1}
let boxed: ((@{(): I32}, U8) | None) = (f, 1)
let nested: ((U8, U8), U8) = ((1, 2), 1)
nested is boxed
```

This comparison crashed the program. It now gives `false`.

When the type of the tuple with the bare lambda element was a union, `is` gave `true` for a bare lambda element and a `Pointer[None]` element that held the same address. It now gives `false`, as it does for a bare lambda value and a `Pointer[None]` outside a tuple.

## Fix compiler crashes and false rejections for tuple literals in unions

Previously, `ponyc` crashed during code generation when a tuple literal with a union-of-tuples target type appeared inside a tuple destructuring, inside an outer tuple variable or argument, or inside extra parentheses in an assignment or function call. `ponyc` could also produce wrong `match` results at runtime when a tuple literal appeared inside a multi-statement parenthesized block or inside a plain tuple nested within a union variant, or when its target type used a nested union type alias or included an empty interface. In addition, `ponyc` falsely rejected valid calls and partial applications that passed a tuple literal to a union-of-tuples parameter when the tuple contained an ephemeral `iso^` element, when auto-recovery applied to an `iso` receiver or constructor call, when the call appeared inside a `recover` block, or when a partial application captured the tuple.

`ponyc` now compiles these tuple literals without crashing, produces the right `match` results at runtime, and accepts valid calls, auto-recovered constructor calls, and partial applications that pass tuple literals to union-of-tuples parameters.

For example, the following program now compiles and runs:

```pony
class Boxed
  var a: ((U64, ((U8, U8) | String val)) | None) = None

actor Main
  fun tag take(x: ((U64, ((U8, U8) | String val)) | None)) =>
    None

  new create(env: Env) =>
    let b: Boxed ref = Boxed
    (b.a, _) = ((U64(1), (U8(2), U8(3))), "")
    b.a = (((U64(1), (U8(2), U8(3)))))
    take(((U64(1), (U8(2), U8(3)))))
```

## Fix matching tuples against empty interfaces such as `Any`

Matching or casting a union that contained a tuple member with incompatible element capabilities (such as `((Foo ref, Bool) | F32)`) against an empty interface like `Any val` previously compiled and bound the tuple as `Any val` at runtime, creating a `val` alias of a live `ref` object. Casting an `Any iso` or `Any trn` value to a tuple with incompatible element capabilities using `as` (such as `(consume x) as (Foo iso, Foo iso)`) also compiled and allowed incompatible references to the same object. In addition, casting to an aliased capability using `as` (such as `x as Any iso!` or `x as T!`) produced an unaliased capability instead of producing the aliased type.

A tuple now matches or casts to an empty interface only when every element satisfies the interface's capability and ephemerality. Casting an empty interface to a tuple with incompatible element capabilities using `as` is now a compile error. Casting with `as` to an aliased capability now keeps the aliased result type (such as `Any tag` for `Any iso!` and `T!` for `T!`), so code that uses the result as an unaliased capability is now a compile error. Direct capability-safe matches of a tuple against an empty interface (such as matching `(U8, Bool)` against `Any val`) now compile instead of failing with "this pattern can never match". An `\exhaustive\` match on a `Bool` (or a tuple containing a `Bool`) against a supertype such as `Any val` now compiles.

Generic code that matches `(T^ | (T^, U32))` against `let v: T` when `T` has an empty-interface constraint such as `Any #any` (the default) now fails to compile because `T` can be instantiated with an empty interface such as `Any iso`. Tighten `T`'s constraint to a non-empty trait or interface if `T` does not need to accept empty interfaces.

Before:

```pony
class Container[T: Any #any]
  fun pick(): (T^ | (T^, U32)) ? => error

  fun take() ? =>
    match pick()?
    | let v: T => None
    end
```

After:

```pony
trait NonEmpty
  fun f()

class Container[T: NonEmpty #any]
  fun pick(): (T^ | (T^, U32)) ? => error

  fun take() ? =>
    match pick()?
    | let v: T => None
    end
```

## Fix break values in discarded loops being treated as needed

The compiler previously treated the value expression of a `break` statement as used even when the target `while`, `repeat`, or `for` loop was in a discarded position. As a result, the compiler rejected valid programs when a discarded loop broke with `_`, an assignment to an uninitialised or consumed variable, or a `let` declaration. It also rejected discarded `break` values that combined a `struct` with another type, combined differing bare lambdas, produced an `iftype` result valid only under the `iftype`'s condition, chained `this.>m()` in a `struct`'s provided method, or auto-recovered a call with a non-sendable result.

For example, the compiler previously rejected both loops in this program:

```pony
struct S
  var v: U32 = 0

actor Main
  new create(env: Env) =>
    var c: Bool = true
    var x: U32
    while c do
      break if c then S else U32(0) end
    end
    while c do
      break (x = 1)
    else
      x = 0
    end
    None
```

The compiler now checks whether the result of the loop targeted by `break` is used, including when `break` appears inside a nested loop's `else` clause, a loop condition, a lambda capture initialiser, or a non-actor object literal field initialiser. Programs with discarded `break` values now compile.

## Fix the garbage collector freeing live data with `iso!` and `trn!` type arguments

The garbage collector could free data that was still in use. This happened when a program used a generic type both with an `iso` or `trn` type argument and with the alias of that type argument, such as `Cell[A]` and `Cell[A!]` in generic code where `A` is `String iso`. The program then crashed or read wrong data.

`match` also took the two types for one. A value of type `G[String iso!]` matched `G[String iso]`, though they are different types:

```pony
class G[A]

class Make[A]
  fun apply(): G[A!] ref => G[A!]

actor Main
  new create(env: Env) =>
    let a: Any ref = Make[String iso]()
    match a
    | let _: G[String iso] ref => env.out.print("iso")
    | let _: G[String iso!] ref => env.out.print("iso!")
    end
```

This printed `iso`. It now prints `iso!`.

A program that passes an `iso^` or `trn^` type argument to a generic type or method can now take the wrong case of a `match`, if the generic code uses `A!` inside another type argument, such as `G[A!]`. The case then reads the value as another type. Passing `iso^` and `trn^` type arguments was already unsound, and we plan to make the compiler reject them unless a type parameter allows them. Until then, use `iso` and `trn` type arguments in such code.

## Fix soundness bug in ephemeral tuple viewpoint adaptation

Previously, the compiler distributed an ephemeral `iso^` or `trn^` origin (and generic ephemeral origins `T^` that could instantiate to `iso^` or `trn^`) independently across each element of a tuple. When a tuple contained two or more potentially non-sendable elements (such as `(String ref, String ref)` or `(String ref, String box)`), reading the tuple through a consumed `iso` or `trn` receiver could produce a `val` alias alongside a mutable `ref` (or duplicate `iso` aliases) to the same object. The same unsound aliasing occurred when an intersection or a generic type parameter could instantiate to such a tuple.

Now, when an ephemeral `iso^` or `trn^` viewpoint (or a generic `#send^` or `#any^` viewpoint at its `iso^` or `trn^` instantiations) adapts a tuple with two or more simultaneous potentially non-sendable elements (including across nested tuples), sendable elements keep normal ephemeral adaptation while potentially non-sendable elements adapt through `val->`. Projecting a potentially non-sendable element from such a tuple (such as `((consume holder).pair)._1`) now adapts that element through `val->` instead of adapting it through `iso^->` or `trn^->`.

An ephemeral `iso^`, `trn^`, `#send^`, or `#any^` viewpoint also adapts every member of an intersection uniformly through `val->` so the members remain compatible in two cases: when the intersection itself can hold two or more simultaneous potentially non-sendable elements, or when an intersection with at least one potentially non-sendable member sits inside a tuple that can hold two or more simultaneous potentially non-sendable elements. When that viewpoint adapts a potentially non-sendable type parameter whose constraint allows tuple instantiations, the compiler adapts the type parameter through `val->`. Tuples with zero or one potentially non-sendable element, and non-ephemeral `iso->` and `trn->` viewpoints, are unchanged.

If existing generic code constrains a type parameter `A` to `Any` or an empty interface with a non-sendable capability (such as `Any #any` or `Any ref`) and uses an ephemeral `iso^` or `trn^` viewpoint over `A` where an `iso^` or `trn^` capability is required, constrain `A` to a non-tuple trait or interface, or accept `val->A`:

Before:

```pony
fun extract[A: Any ref](holder: Holder[A] iso): Any iso^ =>
  (consume holder).value
```

After:

```pony
trait NonTuple
  fun tag marker()

fun extract[A: NonTuple ref](holder: Holder[A] iso): Any iso^ =>
  (consume holder).value
```

## Fix definite assignment for uninitialised var locals in match guards

Previously, `ponyc` accepted programs that declared an uninitialised `var` local in an unparenthesized `match` guard without assigning it on every path through the guard, as long as the case body assigned it. `ponyc` also accepted these programs when the guard assigned the variable only conditionally, such as in an `if` branch or on the right-hand side of a short-circuiting `and` or `or`. When the guard evaluated to `false`, the case could exit without assigning the variable.

`ponyc` now rejects such programs with `Local variable k is not assigned a value in all code paths`. To fix affected code, initialise the `var` at declaration, assign it on every path through the guard that doesn't jump away (for example, with `return` or `error`), or declare it inside the case body if only the body uses it.

Before:

```pony
actor Main
  new create(env: Env) =>
    let x: U8 = 1
    let c = env.args.size() > 1
    match x
    | let v: U8 if var k: U8; c and ((k = 1); true) =>
      k = 2
    else
      None
    end
```

After:

```pony
actor Main
  new create(env: Env) =>
    let x: U8 = 1
    let c = env.args.size() > 1
    match x
    | let v: U8 if var k: U8 = 0; c and ((k = 1); true) =>
      k = 2
    else
      None
    end
```

## Fix constructor shorthand on a consumed field

When a method, constructor, or field initialiser consumed a `var` field of `this` and reassigned it with constructor shorthand in the same expression, the compiler rejected the program with "Cannot reference consumed field or a field of the same type after consume or in any function called." Constructor shorthand uses only the field's type and does not read the field, so these programs are valid. They now compile.

```pony
class C
  new iso create() => None

class Holder
  var f: C iso = recover C end

  fun ref reset() =>
    f = (consume f; f.create())
```

Constructor shorthand on a consumed field of `this` also compiles through `this.f.create()`, with type arguments, on a field whose type is an actor, and on captured `var` fields inside lambda bodies and object-literal methods. A constructor call on a field of `this` before the `consume` in the same expression, such as `f = Take(f.create(), consume f)`, also compiles now.

## Fix type argument inference when a default type argument violates its constraint

When a type parameter has a default type argument, the compiler uses the default if the call's arguments fit it. It did so even when the default wasn't allowed by the type parameter's own constraint, and then reported an error:

```pony
class Holder[A]
  new create() => None
  new init[B: (A & Any #alias) = A](from: B) => None

actor Main
  new create(env: Env) =>
    Holder[(String iso | None)].init(None)
```

Here the default for `B` is `(String iso | None)`, which `#alias` doesn't allow. The compiler now infers `B` from the argument in this case, as `None`, and the program compiles.

If the arguments don't give a type for the type parameter, as with a numeric literal, the call is still an error.

## Fix match capture soundness checks for viewpoint-adapted types

Previously, the compiler rejected two kinds of valid matches on viewpoint-adapted types. First, it rejected capturing `iso` or `trn` from an ephemeral viewpoint-adapted operand, such as `(consume o).inner` where `o` is `Outer[A] iso`, `inner` has type `A`, and `A: Inner ref`. Second, it rejected capturing `box->A` or `val->A` (where `A` is constrained to `iso`, `trn`, `#send`, or `#any`) from a non-ephemeral operand. Conversely, invalid matches that captured a viewpoint-adapted `iso` or `trn` (such as `iso->A` or `trn->A` with `A: Inner ref`) from a non-ephemeral operand compiled instead of failing. At run time, the program either failed to match the arm or hit unreachable code and crashed.

Both kinds of valid captures now compile. Invalid captures such as `let y: iso->A` without consuming the `match` operand now fail to compile with `this capture is unsound` or `this capture violates capabilities`.

To fix affected code that captures a viewpoint-adapted `iso` or `trn` from a local variable or parameter, consume the `match` operand:

Before:

```pony
class Inner

actor Main
  fun take[A: Inner ref](x: Inner iso) =>
    match x
    | let y: iso->A => None
    end

  new create(env: Env) => None
```

After:

```pony
class Inner

actor Main
  fun take[A: Inner ref](x: Inner iso) =>
    match consume x
    | let y: iso->A => None
    end

  new create(env: Env) => None
```

## Fix soundness bug when aliasing occurs between chained viewpoint adaptations

Previously, the compiler dropped intermediate aliasing when it adapted an aliased viewpoint-adapted type through a second viewpoint (for example, through `type Aliased[X: Any #any] is X!` or `type IsoStr is iso->String ref` used as `IsoStr!`). The compiler also dropped aliasing when adapting an aliased member of a type-parameter constraint union through a viewpoint. As a result, the compiler could adapt a `tag` reference into a mutable `iso`, so a program could mutate an immutable `val` value at run time.

The compiler now preserves aliasing and ephemerality across chained viewpoint adaptations and constraint unions. The compiler now rejects programs that previously compiled only because of the dropped aliasing.

## Fix type argument inference choosing the wrong type when a type parameter has a default

When a type parameter has a default type argument, the compiler uses the default if the call's arguments fit it, and otherwise infers the type from the arguments. It could make the wrong choice when a call has more than one type parameter to infer, or when an argument is a numeric literal.

It could drop a default that the arguments fit:

```pony
interface val Wide
  fun has(): U8

primitive Item is Wide
  fun has(): U8 => 0

primitive Bar
  fun foo[A: Any val = Wide, B: Any val = U8](a: A, b: B) => None

actor Main
  new create(env: Env) =>
    Bar.foo(Item, U8(1))
```

`A` was inferred as `Item`, because of the argument for `b`. It is now `Wide`, the default. The same happened when one argument involves both type parameters, as with `x: (A, B)`.

It could also keep a default that the arguments don't fit, and then report an error. With `class C[A: Any #any = U8]` and `new create[M: Any #any](x: (A, M))`, the call `C((env, env))` now compiles with `A = Env`. A numeric literal could also cause an error: with `[A: Any val = Any val](a: A, b: A)`, passing `U8(1)` and `2` now compiles with `A = U8`.

A call that now uses the default can behave differently, for example if the method uses `iftype` or `match` on the type. Some calls that compiled before are now errors, because the default is wider than the type that was inferred. This happens when your code or another type parameter's constraint needs the narrower type, or when another argument does, such as the array literal `[2; 3]` or a lambda with no parameter types. Write the type arguments to fix it:

```pony
interface val Eats[T]
  fun eat(t: T)

primitive EatsItem is Eats[Item]
  fun eat(t: Item) => None

primitive Baz
  fun foo[A: Any val = Wide, B: Eats[A]](a: A, b: B) => None
```

Before:

```pony
Baz.foo(Item, EatsItem)
```

After:

```pony
Baz.foo[Item, EatsItem](Item, EatsItem)
```

## Fix compiler crash when a numeric literal is given a nested viewpoint type

The compiler crashed when the expected type of a numeric literal was a viewpoint of a viewpoint:

```pony
class G[X: Any #any, Y: Any #any, Z: (Real[Z] val & Number)]
  fun bar() =>
    let a: X->Y->Z = 2
```

It now reports an error, because the literal's type isn't a subtype of `X->Y->Z`. If a number type fits the viewpoint, the literal gets that type.

## Fix definite assignment for uninitialised var locals in scopes with no normal exit

Previously, `ponyc` rejected an uninitialised `var` local with `Local variable ... is not assigned a value in all code paths` even when every `return`, `break`, `continue`, or `error` path leaving its scope assigned the variable. Conversely, `ponyc` accepted some invalid programs that left an uninitialised `var` local unassigned on a path leaving a scope with no normal exit, such as an `if` expression whose branches both return when its condition assigns the variable in only one branch.

`ponyc` now checks every reachable `return`, `break`, `continue`, or `error` path leaving the scope of an uninitialised `var` local when that scope has no normal exit, including assignments made in `try ... then` clauses that run along that path. Programs that assign the variable on every path leaving the scope now compile, and programs that leave the variable unassigned on any such path now fail to compile.

To fix affected code, assign the variable on every path that leaves its scope or give it an initialiser:

Before:

```pony
actor Main
  new create(env: Env) =>
    run(false)

  fun run(c: Bool): String =>
    var y: String
    if (if c then y = "a"; true else false end) then
      return "t"
    else
      return "e"
    end
```

After:

```pony
actor Main
  new create(env: Env) =>
    run(false)

  fun run(c: Bool): String =>
    var y: String = ""
    if (if c then y = "a"; true else false end) then
      return "t"
    else
      return "e"
    end
```

## Fix pony-dep not starting on macOS without Homebrew's OpenSSL

The `pony-dep` in the macOS releases loaded OpenSSL from Homebrew's directory. On a Mac without Homebrew's `openssl@3`, it failed to start with a "Library not loaded" error.

`pony-dep` now has its TLS library built in, and runs on every macOS version that ponyc supports.

## Fix type argument inference for a call with an untyped bare lambda argument

When a parameter's type is a bare lambda type that names a type parameter, you couldn't pass it a bare lambda with an untyped parameter unless you wrote the type arguments:

```pony
primitive P
  fun apply[A](f: @{(A): A}, x: A): A => x

actor Main
  new create(env: Env) =>
    P(@{(y) => y}, U32(1))
```

This was an error, "a lambda parameter must specify a type or be inferable from context". The same call with a regular lambda, `{(y) => y}`, compiled. Both now compile: the compiler infers `A` from the other argument, and then the type of `y` from `A`.

## Fix aliasing and capability checks on type parameter constraints

The compiler had several bugs when checking type parameter constraints containing unions, intersections, type aliases, capability sets, or viewpoint-adapted types. Given `type Aliased[X: Any #any] is X!` and `type IsoA is A iso`, the compiler could drop aliasing (`!`) for `T: (Aliased[A iso] | B val)`, and for `X: (A iso | B ref)` or `X: (IsoA | B ref)` when aliased as `X!`. For union constraints such as `T: (A #send | B ref)`, the compiler could drop `A #send` from the constraint and accept returning `x: T` as `B ref`. It could also allow returning or assigning a concrete value to an aliased or viewpoint-adapted type parameter that can instantiate to `iso` or `trn`, such as `fun bad[T: A iso](a: A tag): T! => a`. As a result, a program could mutate a `val` object or treat a value of one class as another class. The compiler also gave valid aliased union constraints such as `X: (A trn | B box), Y: X!` capability `#alias` instead of `box`, rejecting programs where `box` or `#read` was required.

The compiler now preserves aliasing across constraint chains, type aliases, and `consume`, checks every member of a union constraint, rejects a concrete value for an aliased type parameter that can instantiate to `iso` or `trn` unless the value has no other aliases and fits the type parameter, and rejects concrete values for viewpoint-adapted type parameters unless the value's capability is a subtype of every valid instantiation of the adapted type. For valid aliased constraints such as `X: (A trn | B box), Y: X!`, the compiler now gives `Y` capability `box` so programs requiring `box` or `#read` compile. Programs that relied on those unsound checks, or that use a value with other aliases, or one that doesn't fit the type parameter, as an aliased type parameter whose constraint permits `iso` or `trn`, now fail to compile.

## Fix type argument inference for a call with an untyped lambda as a `break` value

When an argument of a generic call is a loop, the value of a `break` in the loop can be a lambda with an untyped parameter. The compiler reported an error for some of these calls:

```pony
primitive P
  fun apply[A](f: {(A): A}, x: A): A => x

actor Main
  new create(env: Env) =>
    var c: Bool = true
    P(
      while c do
        break {(y) => y}
      else
        {(y: U32): U32 => y}
      end,
      U32(1))
```

The error was "a lambda parameter must specify a type or be inferable from context". The same lambda as the value of the loop's body compiled. The call now compiles: the compiler infers `A` from the other argument first, and then the type of `y` from `A`.

A lambda with an untyped parameter, or an array literal with no element type, doesn't give a type argument. As the value of a `break` it could, and that was a mistake. Some calls that relied on it are now errors, "could not infer the type arguments". The same values outside a `break` were already errors. Give the value a type, or write the type arguments:

```pony
primitive Q
  fun apply[A](a: Array[A]) => None
```

Before:

```pony
Q(while c do break [U32(1)] else Array[U32] end)
```

After:

```pony
Q(while c do break [as U32: 1] else Array[U32] end)
```

## Reject `return`, `break`, and `continue` that leave a field consumed

The compiler accepted a `return` inside the right side of an assignment that consumes a `var` field, after the `consume` and before the assignment writes the field back. The field stayed consumed in an object that can outlive the method, so a program could hold two `iso` references to the same object. This applied to a field of `this` in a `fun` or `be`, to a field reached through a field of `this`, and to a field reached through a parameter or a local, in any method. It also applied when the `return` ran a `try ... then` clause that consumed the field. A `then` clause that reassigned the field afterward did not make the `return` safe: the clause runs while the field is consumed, and it can assign a different object to `x` in `x.f` before it writes `x.f`. A `break` or `continue` had the same problem when the field was reached through a local declared inside the loop, including a `for` loop's variable, because that local can refer to an object that outlives the loop. This applied when a `then` clause that the jump ran consumed the field, and when a `match` guard or value pattern consumed it and a later case or the `else` clause jumped. In other cases, the compiler crashed on such a `break` or `continue`.

The compiler now rejects a `return`, `break`, or `continue` that leaves the assignment while the field is consumed, including when a `try ... then` clause that the jump runs consumes the field or reassigns it afterward, and when a `match` guard or value pattern consumes the field and a later case or the `else` clause jumps. The compiler doesn't track what a local refers to, so it rejects this for a field reached through any local, even one that holds a new object. The one exception is a field of an object literal inside that literal's own field initialisers: a jump there leaves before the literal exists.

Before, this compiled:

```pony
class Holder
  var s: String iso = recover iso String end

actor Stealer
  be take(s: String iso) => None

primitive Leak
  fun apply(h: Holder, st: Stealer, c: Bool) =>
    h.s = (st.take(consume h.s); if c then return end; recover iso String end)
```

Now it fails with `this return leaves the assignment to 'h.s' while 'h.s' is consumed`. Finish the assignment before the jump:

```pony
primitive NoLeak
  fun apply(h: Holder, st: Stealer, c: Bool) =>
    h.s = (st.take(consume h.s); recover iso String end)
    if c then return end
```

A `return` that runs a `then` clause or a `dispose()` call inside the assignment on its way out fails at that `try` or `with` instead, with `a return that passes through the then clause of this try leaves the assignment to 'h.s' while 'h.s' is consumed` or `a return that passes through the dispose() call of this with leaves …`, and Info lines at up to three of the `return`s that reach the clause or the call with the field consumed. If there are more than three, the third line counts the rest. A `try` without a `then` clause runs nothing, so a `return` inside one gets the error at the `return`.

## Fix unsound match captures that need an ephemeral operand

Previously, the compiler accepted unsound `match` captures when a capture (such as `iso`, `trn`, viewpoint-adapted `iso`/`trn`, or a type parameter) required an ephemeral operand. Programs with these captures could violate reference capability isolation, or an exhaustive `match` could execute the wrong case and crash with a segmentation fault at run time.

The compiler now rejects these unsound forms with `this capture is unsound`:

- Matching a union containing an ephemeral member (or a consumed `val`, `ref`, `box`, or `tag` member) alongside a non-ephemeral `iso` or `trn` member that can match the capture.
- Matching a `val`, `ref`, `box`, or `tag` operand (consumed or unconsumed) against a viewpoint-adapted `iso` or `trn` capture or a type-parameter capture, except for existing `(A^ | None)`-style unions with `None` or a stateless sentinel primitive alongside an ephemeral member for the same unconstrained type parameter `A`.
- Matching a tuple, a union of tuples, or a tuple of unions that contains a non-ephemeral `iso` or `trn` element.
- Using an explicit ephemeral capture (`let y: A^`), a parenthesized capture (`(let y: ...)`), a whole-tuple capture (`let t: (iso->A, U32)`), a typed don't-care capture (`let _: ...`), or a value pattern whose `eq` parameter requires an ephemeral value on a non-ephemeral operand.
- Matching a tuple pattern containing a capture that requires an ephemeral operand against a union or non-tuple operand whose matching value is not ephemeral, other than the empty-interface `val` operands described below.

Some of these forms with a viewpoint capture, such as `iso->A`, fail with `this capture violates capabilities` instead.

The compiler also rejects two forms with `this capture is unsound` that never broke isolation at run time, because it can't prove the capture safe for every type argument:

- Matching `consume tag x`, where `x` has an unconstrained type-parameter type such as `A`, against an `iso` or `trn` capture such as `let y: Foo iso`. This case never matched at run time, so remove it.
- Matching a `val` operand whose type is an interface with no methods (such as `Any val`), or a union or intersection that contains one, against a tuple pattern with a capture whose type is an unconstrained type parameter, such as `(let x: A, let y: U32)`. This case matched only when the type argument was `val`, `box`, or `tag`. Constrain the type parameter so that every capability it allows can hold a `val` value, for example `A: Any val` or `A: Any #share`.

This tuple match no longer compiles:

```pony
actor Main
  fun m[A](a: Any val): Bool =>
    match a
    | (let x: A, let y: U32) => true
    else
      false
    end

  new create(env: Env) => None
```

Constrain the type parameter:

```pony
actor Main
  fun m[A: Any val](a: Any val): Bool =>
    match a
    | (let x: A, let y: U32) => true
    else
      false
    end

  new create(env: Env) => None
```

Valid matches where an `iso` or `trn` member in a capture union cannot match the operand now compile.

When matching a union with an unconsumed `iso` or `trn` member, consume that value. When the capture does not need an ephemeral value, use a capability that does not require an ephemeral operand, such as `box`, `tag`, or an aliased (`!`) capability.

Before:

```pony
class Inner

class Other
  let s: String = "hello"

actor Main
  fun dup[A: Inner ref](x: Inner iso, v: Other val, b: Bool): String =>
    match (if b then x else consume v end)
    | let y: iso->A => "inner"
    | let z: Other val => z.s
    end

  new create(env: Env) => None
```

After:

```pony
class Inner

class Other
  let s: String = "hello"

actor Main
  fun dup[A: Inner ref](x: Inner iso, v: Other val, b: Bool): String =>
    match (if b then consume x else v end)
    | let y: iso->A => "inner"
    | let z: Other val => z.s
    end

  new create(env: Env) => None
```

## Reject generic match patterns that can be `iso^` or `trn^`

The compiler accepted a `match` capture such as `let y: T^` when `T` is a type parameter that can be `iso` or `trn`, such as `T: Inner #send`. For a type argument that makes the capture `iso^` or `trn^`, such as `Inner iso`, the case never matched, so an exhaustive `match` crashed at run time:

```pony
class Inner

actor Main
  fun f[T: Inner #send](x: T): String =>
    match consume x
    | let y: T^ => "matched"
    end

  new create(env: Env) =>
    let i: Inner iso = recover Inner end
    env.out.print(f[Inner iso](consume i))
```

Now the compiler rejects the capture with `this pattern can never match`, as it already rejected `let y: Inner iso^`. It rejects the capture in the generic function itself, so the program no longer compiles even if it uses only type arguments such as `Inner val`, which worked before. Capture the value without the `^`, as `let y: T`:

```pony
  fun f[T: Inner #send](x: T): String =>
    match consume x
    | let y: T => "matched"
    end
```

A value pattern whose `eq` method takes a `^` type parameter that can be `iso` or `trn`, such as `fun eq(that: A^): Bool` for `A: Inner #send`, had a related bug. When `A` was `Inner iso`, the case never matched, and the `match` took its `else` branch. Now the compiler rejects that pattern with the same error. Declare the parameter without the `^`, as `fun eq(that: A): Bool`.

## Fix matching a type parameter's alias as the type parameter

The compiler accepted a match or `as` that turned a value of a type parameter's alias type, such as `T!`, into a `T`. That is unsafe: with `T` bound to `A iso`, `T!` is `A tag`, so the value can be an `A val`, and the match would give an `A iso` for it. The compiler accepted this program:

```pony
class A
  var v: U64 = 0
  fun ref set(n: U64) => v = n

primitive P
  fun unalias[T: A #send](x: (T! | None)): T ? =>
    consume x as T

actor Main
  new create(env: Env) =>
    let a: A val = recover val A end
    try
      P.unalias[A iso](a)?.set(42)
    end
```

The compiler now rejects this match with "this capture violates capabilities". To get a `T`, match a value of type `T` that you consume, or match the alias as `T!`.

## Fix missing debug information in Windows programs

Programs compiled on Windows had no debug information for their Pony code, so a debugger couldn't show Pony source files or line numbers. The compiler also printed a warning for each package:

```text
lld-link: warning: ignoring debug info with an invalid version (0) in .\hello.main.bc
```

The debug information is now kept, and the warnings are gone.

## Fix type parameters constrained by `X!` being usable as `X`

A type parameter constrained by an alias of another type parameter, such as `Y` in `[X, Y: X!]`, could be used as that other type parameter. When `X` is `iso`, `Y` is `tag`, so this turned a `tag` into an `iso` and let a program change a `val` object:

```pony
class A
  var x: U64 = 0
  fun ref set(v: U64) => x = v

primitive Bad
  fun forge[X, Y: X!](y: Y): X =>
    y

actor Main
  new create(env: Env) =>
    let a: A val = recover val A end
    let a_tag: A tag = a
    Bad.forge[A iso, A tag](a_tag).set(42)
```

The compiler accepted using `Y` as `X` whether `X` had no constraint, a capability-set constraint such as `A #any`, or a union constraint, through longer chains such as `[X, Y: X!, Z: Y]`, and inside lambdas and object literals. It now rejects such a program, and the error includes:

```
X #any ! is not a subtype of X #any: #any! is not a subcap of #any
Y #alias ^ is not a subtype of X #any: Y's constraint is X #any !
```

Related checks also let `X!` stand in for `X`. A type argument whose capability is an alias of `X`'s could be given where `X`'s own capability was required, as in `G[X, Y]` with `class G[X2, Y2: X2]` and `Y: X!`, `g[X, X!](x)` with `fun g[X2, Y2: X2]`, or `C[X]` with `class C[X2, Y2: X2 = X2!]`. And a method whose type parameter is constrained by `X` could implement a trait method whose type parameter is constrained by `X!`. The compiler now rejects such code.

When aliasing every capability `X` can have gives that same capability, as with `X: A #read`, a `Y` can still be used as an `X`, and a `Y` can always be used as an `X!`.

A few valid programs no longer compile. Inside `iftype X <: A val`, `iftype X <: A box` or `iftype X <: A ref`, a `Y` can't be returned as an `X`, even though `Y` then has `X`'s capability. Narrow both type parameters instead:

```pony
class A

primitive P
  // Before: compiled, now rejected
  fun f[X: A #any, Y: X!](y: Y): (X | None) =>
    iftype X <: A val then y else None end

  // After: compiles
  fun g[X: A #any, Y: X!](y: Y): (X | None) =>
    iftype (X, Y) <: (A val, A val) then y else None end
```

Assigning such a `Y` to a variable of type `X` there was already rejected. The same happens when an `iftype` narrows a type parameter in the middle of a chain, as in `fun f[X: A #any, Y: X, Z: Y!](z: Z): (X | None) => iftype Y <: A #read then z else None end`. A constraint cycle that contains a `!`, such as `fun f[X: Y!, Y: X](x: X): Y => x`, is also rejected now, even though the constraints force `X` and `Y` to have the same capability, and aliasing doesn't change that capability.

A `!` written in a type parameter's constraint now keeps its meaning inside lambdas and object literals. A `!` or `^` written in a method's result type, or in the type of a parameter that a partial application leaves open, now keeps its meaning in that partial application. Code like this failed to compile before and compiles now:

```pony
class Box2[T]

primitive P
  fun id[X](x: X!): X! => x
  fun lambda[X, Y: Box2[X!]](y: Y): Box2[X!] => {(y': Y): Box2[X!] => y'}(y)
  fun partial[X](x: X!): X! => (P~id[X]())(x)
```

## Reject generic local and field types that can be `iso^` or `trn^`

The compiler accepted a local or field declared as `T^` when `T` is a type parameter that can be `iso` or `trn`, such as `T: Inner #send` or an unconstrained `T`. Reading such a local gave a `T`, not an alias of it, so with `Inner iso` as the type argument, two reads gave two `Inner iso` references to the same object. This program compiled and exited with code 42:

```pony
use @pony_exitcode[None](code: I32)

class Inner

primitive P
  fun dup[T: Inner #send](x: T): (T, T) =>
    let y: T^ = consume x
    let a: T = y
    let b: T = y
    (consume a, consume b)

actor Main
  new create(env: Env) =>
    let t = P.dup[Inner iso](recover Inner end)
    if t._1 is t._2 then @pony_exitcode(42) end
```

Now the compiler rejects the program with `Invalid type for field of assignment`, as it already rejected `let y: Inner iso^`. A note says that the type, or an element of it, is `iso^` or `trn^` for some type arguments or receiver. The compiler reports the error at each assignment to the local or field. For a field initialiser, it reports the error once, at the field. The same rule covers:

- tuple and union types that contain such a type, such as `(T^, U8)` or `(T^ | None)`
- a viewpoint type whose left side can be `ref`, `trn` or `iso`, such as `ref->T^`, `R->T^` for a type parameter `R: Any #read`, or `this->T^` in a `fun box` of a class or actor
- a type alias that expands to such a type, such as `Eph[T]` for `type Eph[X] is X^`
- an assignment from outside a generic class to a field whose type becomes `T^` through a type argument, such as `foo.f = consume x` where `foo` is a `Foo[T^]`

The compiler rejects these in the generic code itself, so a program that used only type arguments such as `Inner val` no longer compiles either. Declare the local or field without the `^`:

```pony
// Before
let y: T^ = consume x

// After
let y: T = consume x
```

With `let y: T`, the line `let a: T = y` doesn't compile, because reading `y` gives the alias `T!`. No version of `dup` compiles: for `Inner iso`, it would return two references to one `iso` object.

## Fix compiler crash on a match with refcap viewpoints in type arguments

The compiler could crash with ``is_x_sub_x_impl: Assertion `0` failed`` when it checked a `match` or `as` that compared generic types whose type arguments used the same refcap viewpoint over different types, such as `Wrap[box->A]` and `Wrap[box->B]`. The same crash could happen when a match compared a class with an interface such as `Equatable[B]`, if the class's own methods also used such a viewpoint, such as `fun eq(that: box->A)`. For example, the compiler crashed on this program:

```pony
class Wrap[X]

class Holder
  fun f[A: Any val, B: Any val](x: (Wrap[box->A] | None)) =>
    match x
    | let y: Wrap[box->B] => None
    end
```

The compiler no longer crashes on these expressions.

## Fix the garbage collector freeing the fields of objects held as a trait or interface in a union

The garbage collector could free the fields of an object while code could still read them. This happened when a union held the object as a trait or interface member, such as the `U val` in `(T tag | U val)` or the `Any val` in `(Foo ref | Any val)`, and code matched the object out of the union by its class, such as a `B val` where `B` provides `U` and not `T`. Reading the fields then returned other data or crashed the program.

```pony
trait T
trait U
class B is U
  let text: String
  new val create(n: U64) => text = "payload-" + n.string()

actor Main
  let held: Array[(T tag | U val)] = Array[(T tag | U val)]

  new create(env: Env) =>
    held.push(B(1))
    check(env)

  be check(env: Env) =>
    for h in held.values() do
      match h
      | let b: B val => env.out.print(b.text) // could print freed memory
      end
    end
```

The same happened when an actor sent such an object to a behaviour whose parameter has a union type like `(T tag | U val)`, when a tuple was held as the `Any val` in a union such as `(T tag | Any val)`, and when code consumed a union such as `(B iso | B val | None)` before matching a `B val` out of it. Some sends to a behaviour whose parameter is a union could also crash the program, for example sending a tuple held as `Any val` to a `(T tag | Any val | (String val, Foo tag))` parameter, sending a `(Foo iso, Bool)` tuple to a `((Foo tag, Bool) | Any val)` parameter, or sending an object typed as its class to a `(U iso | U val | None)` parameter. Now the garbage collector keeps these fields alive while code can still read them, and these sends no longer crash.

## Fix a compile error when a program declares `pony_asio_event_setnsec` correctly

The `net` and `time` packages declared the runtime function `pony_asio_event_setnsec` with a `U32` result. The function returns nothing. A program that used either package, directly or through another package, and declared the function with the correct `None` result failed to compile with "conflicting calls for FFI function: return values have incompatible types". The two packages now declare it with a `None` result.

A program that has its own declaration of the function with a `U32` result, and uses `net` or `time` directly or through another package, no longer compiles. Change the declaration to `None`:

Before:

```pony
use @pony_asio_event_setnsec[U32](event: AsioEventID, nsec: U64)
```

After:

```pony
use @pony_asio_event_setnsec[None](event: AsioEventID, nsec: U64)
```

## Fix crashes and freed fields with union members that are `box`, `ref`, `trn`, `iso!` or `trn!`

The garbage collector read the fields of an object held in a union with a `box`, `ref` or `trn` member, even when the object could be another actor's object held through a `tag` member of the same union. An example is a class that provides both `T` and `U`, held in a `(T tag | U box)`. Code can't read such an object's fields through that union, but the collector read them while the other actor changed them, which could crash the program. The same happened when the other member was an alias of an `iso`, such as the `T iso!` in `(U box | T iso!)`. Now the collector doesn't read the fields of such an object.

Sending an alias of an `iso` as an argument whose type is a union such as `(U val | T iso!)`, and then sending the `iso` itself, could also crash the program. These sends no longer crash.

The collector also freed the fields of an object held through a `trn!` member, such as the `T trn!` in `(T trn! | String val)`, although code can match a `T box` out of such a union and read them. Those reads returned other data. Now the collector keeps those fields alive.

These fixes cover members of a union. Tuple elements that are `box`, `ref`, `trn` or `trn!`, such as the `U box` in `((Local, T tag) | (Remote, U box))`, still have these problems.

```pony
trait T
  fun text(): String

class C is T
  let _text: String
  new val create(n: U64) => _text = "payload-" + n.string()
  fun text(): String => _text

actor Main
  let held: Array[(T trn! | String val)] = Array[(T trn! | String val)]

  new create(env: Env) =>
    held.push(C(1))
    check(env)

  be check(env: Env) =>
    try
      match held.pop()?
      | let t: T box => env.out.print(t.text()) // could print freed memory
      end
    end
```

## Fix accepting type arguments that fit only one capability of a type parameter's capability set

Take a type parameter `Z` with a capability-set constraint on a class, actor or primitive, or on a `&` constraint that includes one, such as `Z: A #any`. With `class C[X, Y: X]`, `C[Z, A ref]` gives `Y` a type argument that must be in the constraint `Z`. The compiler accepted `C[Z, A ref]` when the capability of `A ref` was any one of the capabilities in the set. But `Z`'s type argument has one capability, and it can be any of them. So when `Z` was `A iso`, an `A ref` could be turned into an `A iso`, and a program could change a `val` object:

```pony
class A
  var x: U64 = 0
  fun ref set(v: U64) => x = v

class C[X, Y: X]
  fun f(y: Y): X^ => consume y

primitive P
  fun h[Z: A #any](a: A ref): Z^ => C[Z, A ref].f(a)

actor Main
  new create(env: Env) =>
    let a: A ref = A
    let i: A iso = P.h[A iso](a)
    let v: A val = consume i
    a.set(42)
    env.out.print(v.x.string())
```

This printed `42`. A type argument for `Y` must now be in the constraint for every capability `Z`'s type argument can have, so the compiler rejects `C[Z, A ref]`, and the error includes:

```
type argument is outside its constraint
  A ref is not in constraint A iso: ref is not in constraint iso
  A ref is not in constraint Z #any: when the type argument is iso
```

The same check applies to inferred and default type arguments, to a type parameter given as the type argument, such as `C[Z, W]` with `W: A #read`, and to the type parameter constraints of a method that implements a trait method. A written capability-set constraint such as `class E[X: A #any]` still accepts `E[A ref]`, and `C[Z, Z]` still compiles.

To pass a type argument such as `A ref` for `Y`, first narrow `Z` to that one capability:

```pony
primitive P
  fun h[Z: A #any](a: A ref) =>
    iftype Z <: A ref then
      C[Z, A ref].f(a)
    end
```

## Allow consuming a field in a `with` initialiser of an assignment that reassigns it

An assignment that reassigns a field can now consume that field in one of its `with` block's initialisers. Before, the compiler rejected this with `consuming a field is only allowed if it is reassigned in the same expression`, even though the assignment gives the field a new value. This also works for the fields of an object literal and the captures of a lambda.

```pony
class Res
  fun dispose() => None

class Foo
  var s: String iso = recover iso String end

  fun ref m() =>
    s = (with r = make_res(consume s) do None end; recover iso String end)

  fun make_res(x: String iso): Res => Res
```

The rest of the assignment follows the same rules as for any other consume of that field. After the `consume`, code can't read the field, including from the `with` object's `dispose()` or another called method. It also can't leave the assignment through an error from a partial call, or through `return`, `break`, or `continue`, before the field gets its new value.

Consuming the field in a `for` loop's iterator also works when the iterator is a class. When the iterator's type is an interface, such as `Iterator[U8]`, `ponyc` reports "can't iterate here while 's' is consumed, because the compiler can't tell which methods this loop calls". An assignment whose `with` initialiser consumes the field and that runs a loop after the `consume` also works.

## Require an auth to make a `net` backend

The `net` package let any code work on a file descriptor that it named by number, with no authority and no FFI. `RuntimeBackend.close(1)` closed the program's standard output, and `PonyAsio.create_event` followed by `PonyAsio.unsubscribe` stopped another actor's socket from getting its events. A package that `--safe` denies FFI could do both.

The types that work on a raw descriptor now need an authority:

- `RuntimeBackend` and any other `TCPBackend` take a `TCPBackendAuth` in their constructor. A `TCPBackendAuth` is made from `AmbientAuth`, `NetAuth` or `TCPAuth`.
- `UDPRuntimeBackend`, `ConnectedUDPRuntimeBackend` and any other `UDPBackend` or `ConnectedUDPBackend` take a `UDPBackendAuth`. It is made from `AmbientAuth`, `NetAuth` or `UDPAuth`.
- `RuntimeAsio` and any other `AsioBackend` take an `AsioBackendAuth`. It is made from `AmbientAuth`, `NetAuth`, `TCPAuth` or `UDPAuth`.
- `PonyAsio` is no longer public. Use a `RuntimeAsio`. It has the same functions, but `create_event` and `create_timer_event` no longer take the actor.

A program that uses `TCPListener`, `TCPConnection`, `UDPSocket` and `ConnectedUDPSocket` with their default backends doesn't change. Each of them makes its backend from the authority it already takes.

A program that implements a backend must add the auth parameter to its constructor. A class passed as a backend type argument gets the authority from the listener, connection or socket that makes it, so it can make the real backend it wraps.

Before:

```pony
class CountingBackend is TCPBackend
  let _real: RuntimeBackend = RuntimeBackend

  new create() => None
```

After:

```pony
class CountingBackend is TCPBackend
  let _real: RuntimeBackend

  new create(auth: TCPBackendAuth) =>
    _real = RuntimeBackend(auth)
```

A program that calls `PonyAsio` must make a `RuntimeAsio`.

Before:

```pony
let event = PonyAsio.create_timer_event(this, nsec)
```

After:

```pony
let asio = RuntimeAsio(AsioBackendAuth(NetAuth(env.root)))
let event = asio.create_timer_event(nsec)
```

A program that only needs a timer can use `Timers` in the `time` package, which needs no authority.

## Reduce generated code size for sends to union-typed behaviour parameters

When a behaviour parameter's type is a union that mixes `val`, `tag` or mutable members, such as `(Foo iso | Bar val)`, or that has a tuple member, the compiler emitted that parameter's garbage collector code at every send to the behaviour. Programs with many such sends grew large. A program with 200 sends to a union of 32 classes had a 528 KB code section, and a program with 200 sends to a union of 16 tuple types had an 853 KB code section.

The compiler now generates that code once for each such type, and each send calls it. The same two programs now have 285 KB and 299 KB code sections, and they compile in 2.5 s and 2.6 s instead of 4.3 s and 9.0 s.

## Fix use of consumed variables after branches, loops, and `match` guards and patterns

The compiler accepted some programs that use a variable after consuming it. If code consumed a variable inside a branch and then reassigned it on only some paths, code after the branch could still use it. If a loop body consumed a variable and reassigned it on only some paths, the next pass through the loop could use the consumed value. A `match` guard or value pattern could consume a variable, and a later case or the `else` clause could still use it. In each case, a program could keep two `iso` references to one object, or change a `String val`.

```pony
if a then
  if a then keep = consume x end
  if b then x = recover String end end
end
x.append("more")
```

```pony
while n < 2 do
  n = n + 1
  keep = consume y
  if d then y = recover String end end
end
```

```pony
match U8(1)
| let q: U8 if (sink.take(consume x); false) => recover String end
else
  consume x
end
```

These programs are now rejected, with `can't use a consumed local or field in an expression` or `identifier 'y' is consumed when the loop exits`.

The same change fixes some false errors about constructors. A constructor no longer gets `field left undefined in constructor` when it assigns a field in a `repeat` loop's condition, in a `repeat` loop's body before a `continue`, in the body of a `try` that can't raise an error and has a `then` clause, or in every case of an exhaustive `match` that sits inside another expression, such as a branch of an `if`. The `field left undefined in constructor` error now has a note that points at the constructor. Before, the compiler reported a separate error at the constructor.

## Fix cleanup and the `_final` check being skipped for a default argument of a partial application

When you call a partial application and leave out an argument that has a default, the call evaluates the default. Two things went wrong with that default. A direct call was not affected.

Cleanup code in the default did not run when an error passed through it. A `with` block did not call `dispose`, and a `try` did not run its `then` clause when its `else` clause raised an error.

```pony
use @printf[I32](fmt: Pointer[U8] tag, ...)

class D
  new create() => None
  fun v(): U8 ? => error
  fun dispose() => @printf("disposed\n".cstring())

primitive P
  fun f(a: U8 = try with d = D do d.v()? end else 0 end): U8 => a

actor Main
  new create(env: Env) =>
    let g = P~f()
    g()
```

`g()` did not call `dispose`, so this program printed nothing. It now prints `disposed`, as a program that calls `P.f()` already did.

A `_final` method can't create actors or send messages. The compiler accepted a `_final` method that did so through such a default.

```pony
actor A
  new create() => None

primitive P
  fun f(a: A = A): U8 => 0

class C
  fun _final() =>
    let g = P~f()
    g()
```

This compiled. It's now rejected with "_final cannot create actors or send messages", as a direct call `P.f()` in `_final` already was.

A default that sends a message is rejected too. So is a default that calls a method on an interface, trait or union value, because the method that runs is not known until run time.

## Fix use of freed memory in tuples held as `tag`

A tuple held only through a `tag` reference, such as an `Any tag`, didn't keep its elements alive. When an element was itself a boxed value, like the `U64` in a `((U64 | None), U8)`, the garbage collector could free it while the tuple still referred to it. Comparing the tuple with `is` or taking its `digestof` then read freed memory, giving wrong results or a crash. For example, a tuple sent like this, where `keep` takes an `Any tag`:

```pony
let inner: (U64 | None) = U64(0x1122334455667788)
let as_tag: Any tag = (inner, U8(3))
receiver.keep(as_tag)
```

Holding a tuple through `tag` now keeps its elements alive for as long as the tuple is alive. An actor inside such a tuple is kept alive too, so its finaliser can run later than before.

## Fix type parameters constrained by other type parameters

An `iftype` condition or method guard on a type parameter whose constraint is another type parameter failed with "type parameter constraint has no valid capability", even though the program was valid:

```pony
class G[A: Any val, B: A]
  new create() => None
  fun f(b: B): String =>
    iftype B <: Stringable val then b.string() else "no" end

actor Main
  new create(env: Env) => env.out.print(G[U8, U8].f(3))
```

`iftype U <: T`, with `T` and `U` both constrained, failed with the same error. So did a type parameter whose constraint is a later type parameter with an `&` constraint, such as `class G[C: B, B: (A & Stringable val), A: Any val]`, with no `iftype` at all. These programs now compile.

The `iftype` example above now also compiles when the constraints form a cycle, as in `class G[A: B, B: A]`. A cycle like that constrains nothing, so calling a method on a `B` outside such an `iftype`, as in `fun f(b: B): String => b.string()`, is an error: "couldn't find 'string' in 'B'". The compiler used to crash on that call instead.

## Fix a `let` or `embed` field that a constructor could assign twice

A constructor could assign a `let` or `embed` field on some paths and then assign it again, so the field changed after it had a value:

```pony
class Foo
  let f: String
  new create(c: Bool) =>
    if c then f = "x" end
    f = "y"
```

The compiler now rejects this with `can't assign to let field 'f' more than once`. One way to hit it is to assign the field in a `try` and assign a default after it. The assignment after the `try` also runs when the `try` succeeds, so it replaced the value assigned in the `try`:

```pony
class val Config
  new val create(env: Env) ? =>
    if env.args.size() < 2 then error end

  new val none() => None

actor Main
  let c: Config

  new create(env: Env) =>
    try
      c = Config(env)?
    end
    c = Config.none()
```

Assign the field once, from a `try` expression:

```pony
class val Config
  new val create(env: Env) ? =>
    if env.args.size() < 2 then error end

  new val none() => None

actor Main
  let c: Config

  new create(env: Env) =>
    c = try Config(env)? else Config.none() end
```

Putting the default in the `try`'s `else` clause also works, but only if nothing after the assignment in the `try` can raise an error.

As with reads of variables that may be undefined, the compiler follows every path through the constructor's control flow and doesn't use the values of conditions. So it also rejects a second assignment on a path that no run of the program takes:

```pony
class Foo
  let f: String
  new create(c: Bool) ? =>
    if c then f = "x" end
    if not c then f = "y" else error end
```

## Fix nested `_` wildcards in tuple `as` casts

Previously, using `_` inside a nested tuple in an `as` cast failed to compile with `can't use '_' as a type name`. For example, `x as (Foo, (Bar, _))` and `x as (Foo, (_, _))` were rejected, even though `_` worked directly inside a top-level tuple `as` target.

Nested `_` wildcards now work at any tuple nesting depth in `as` casts. When a cast matches, the result omits `_` elements and inner tuples made only of `_`, and unwraps any remaining one-element tuple at any nesting depth. The compiler rejects a cast when no element remains overall, such as `x as (_, (_, _))`.

## Fix `pony-dep add` failing on bare config filenames

Previously, running `pony-dep add` with a config file that had no directory component (such as `dep.conf` instead of `./dep.conf`) failed with `error: cannot create output directory: dep.conf/.pony-dep-add-<name>` when the file already existed. When the file did not exist, `pony-dep add` created a directory named `dep.conf` and then failed with `error: cannot read config file: dep.conf`.

`pony-dep add` now treats bare config filenames as files in the current working directory, matching `./dep.conf`.

## Fix compiler crash when a local declaration without an initialiser is used as a value

A `var` declaration without an initialiser has no value, but the compiler accepted one in a position that needs a value, as long as the variable was assigned later. The compiler then crashed:

```pony
actor Main
  new create(env: Env) =>
    var x: U8 + 1
    x = 3
    env.out.print(x.string())
```

The same crash happened for a declaration used, for example, as an array element, as the right side of an assignment, as the whole `if` or `while` condition or `match` guard, as an operand of `is`, `and`, `or`, or `as`, or inside a `match` value pattern:

```pony
actor Main
  new create(env: Env) =>
    match true
    | [var p: String].values().has_next() =>
      p = "ok"
      env.out.print(p)
    end
```

The compiler now rejects these programs with `can't use a local declaration without an initialiser as a value`. A declaration followed by more expressions, such as `while var x: U32; x = count; x < 3 do`, still compiles.

The new error also applies to code that the compiler does not generate, such as a method that nothing calls or an `ifdef` branch for another platform. Such code used to compile and now fails to compile. To fix it, give the variable an initialiser or declare it on its own line before you use it:

```pony
// Before
var x: U8 + 1
x = 3

// After
var x: U8 = 3
x + 1
```

## Reject ephemeral receivers and `fun iso`/`fun trn` methods in `addressof`

Taking the address of a non-bare method (`addressof r.m`) produces a bare lambda type whose first parameter has the receiver's type. Bare function parameters cannot be ephemeral (`iso^` or `trn^`), and calling a `fun iso` or `fun trn` method requires an ephemeral receiver with no automatic recovery.

Previously, `ponyc` did not reject ephemeral receivers in `addressof`:

```pony
use @sink[None](p: Pointer[None] tag)

class C
  fun trn take() => None

actor Main
  new create(env: Env) =>
    @sink(addressof (recover trn C end).take)
```

For always-ephemeral receivers (`C iso^`, `C trn^`, or `A^` for `A: C iso`), `ponyc` failed with `illegal type for parameter` pointing at the class, local, or parameter declaration instead of the `addressof` expression. For generic receivers that are `iso^` or `trn^` for some instantiations (such as `(consume x)` where `x: A` and `A: C #send` or `A: C #any`), `ponyc` compiled the program without reporting an error. For `fun iso` and `fun trn` methods on non-ephemeral `iso` or `trn` receivers, `ponyc` printed `Perhaps you meant to consume this variable` even though consuming the receiver produces an illegal ephemeral parameter.

The compiler now rejects these directly at the `addressof` expression:

- For `addressof` on a `fun iso` or `fun trn` method, `ponyc` reports `can't take the address of a 'fun iso' method` or `can't take the address of a 'fun trn' method`.
- For `addressof` on a non-bare method, `ponyc` reports `invalid receiver type for addressof` when the receiver type is ephemeral. It reports the same error when the receiver type can instantiate to `iso^` or `trn^` for some type arguments or enclosing receiver, including inside unions, intersections, type aliases, and viewpoints such as `ref->A^` or `this->A^` in a class `fun box`.

Generic code that took the address of a non-bare method on a consumed receiver whose type parameter can be `iso` or `trn` no longer compiles, even when instantiated only with `val` or `tag`. Keep the receiver unconsumed when taking the method's address:

```pony
// Before
fun register[A: C #send](x: A) =>
  @sink(addressof (consume x).noop)

// After
fun register[A: C #send](x: A) =>
  @sink(addressof x.noop)
```

## Reject `^` in a type parameter constraint that comes through a type alias or is written on a lambda type

Pony doesn't allow an ephemeral (`^`) type in a type parameter constraint, and the compiler already rejected one written directly, such as `[A: String iso^]`. It accepted the same constraint when the `^` came through a type alias, or when it was written on a lambda type. The compiler now rejects both:

```pony
type Ephem is String iso^
type Eph[X] is X^

class C1[A: Ephem]                            // now an error
class C2[A: Eph[String iso]]                  // now an error
class C3[A: (Eph[String iso] | String val)]   // now an error
class C4[A: {()} iso^]                        // now an error
```

For a type alias, the error reads "can't use an ephemeral (^) type in a type parameter constraint, including through a type alias". For a lambda type, it's the existing "can't specify ephemeral (^) in a type parameter constraint". A capability applied to such an alias keeps the `^`, so `[A: Ephem val]` is rejected too. Write the constraint without the `^`:

```pony
class C1[A: String iso]
```

A constraint such as `[T: Ephem]` admits only `String iso^`, so a function that relied on it can take the concrete type instead:

```pony
// Before
fun f[T: Ephem](a: String iso): T! => consume a

// After
fun f(a: String iso): String iso^ => consume a
```

`^` stays valid where it was valid before: on an `iftype` right side (`iftype A <: Ephem`), inside a type argument (`[A: Producer[String iso^]]`), and in a lambda type's return type. An alias with `!` applied, such as `[A: Ephem!]`, is also still valid, because `(String iso^)!` is `String iso`.

The compiler also now reports a tuple or an arrow that reaches a constraint through a type alias even when nothing uses the type parameter. Before, `fun f[A: TT]()` with `type TT is (U8, U8)` compiled, and only a use of `A` produced the error. The error now comes once, from the type parameter's definition, instead of once for each use outside an `iftype` that narrows the type parameter.

## Stop applying outer type constraint rules inside lambda types

Previously, `ponyc` applied outer type-constraint and `iftype` right-hand-side rules to the parameter types, return type, and type-parameter default arguments inside a lambda type (`{...}`) or bare lambda type (`@{...}`). That caused three bugs:

- Valid tuple types inside lambda types and bare lambda types in type-parameter constraints (such as `class C[A: {((U8, U8))} val]`, `class C[A: {(): (U8, U8)} val]`, `class C[A: @{((U8, U8))}]`, and `class C[A: {[B = (U8, U8)](B)} val]`) failed to compile with `tuple types can't be used as type constraints`.
- Valid viewpoint (`->`) types inside lambda types and bare lambda types in constraints and `iftype` right-hand sides (such as `fun box f[A: {(this->String ref)} val]()` and `iftype A <: @{(this->String ref)}`) failed to compile with `arrow types can't be used as type constraints`.
- Invalid capability sets inside lambda-type and bare-lambda-type parameter types, return types, and default type arguments inside constraints and `iftype` right-hand sides (such as `class C[A: {(String #read)} val]` or `iftype A <: @{(String #read)}`) were accepted when uninstantiated.

`ponyc` now accepts tuple types and viewpoint (`->`) types in those positions and rejects capability sets there. Type-constraint rules still apply to the lambda type's own outer capability (such as `class C[A: {()} #read]`) and to the constraints of type parameters declared by the lambda type itself (such as `class C[A: {[B: String #read](B)} val]`).

Capability sets in parameter types, return types, or type-parameter default arguments of lambda types or bare lambda types inside constraints or `iftype` right-hand sides no longer compile. Replace the capability set with a concrete capability or introduce a type parameter on the lambda type:

```pony
// Before
class C[A: {(String #read)} val]

// After (concrete capability)
class C[A: {(String box)} val]

// After (type parameter on the lambda type)
class C[A: {[B: String #read](B)} val]
```

## Fix GC tracing of an object held through an intersection in a union

When a value's type was a union with an intersection member, such as `((T1 ref & T2 ref) | U tag)`, the garbage collector could trace an object as if it matched the intersection when it matched only one part of it. An object that provided `T1` and `U` but not `T2` was traced as `ref`, though it could be held only through `U tag`. If another actor had a writable reference to that object and was changing it, the collector could read the object's fields while they changed.

```pony
trait T1
trait T2
trait U

class C is (T1 & U)
  var x: String = ""

actor Writer
  let _c: C

  new create(c: C iso) =>
    _c = consume c

  be write() =>
    _c.x = _c.x + "a"

actor Main
  var held: ((T1 ref & T2 ref) | U tag | None) = None

  new create(env: Env) =>
    let c: C iso = recover iso C end
    held = c
    Writer(consume c).write()
```

Here `Main` holds the `C` only as `U tag`, and `Writer` changes it. `Main`'s garbage collector traced the `C` as `ref`, so it could read the `C` while `Writer` changed it. The collector now traces an object through an intersection member only when the object provides every part of that intersection. An object in a tuple that is itself held through a union or an interface, such as the `C` in a `((((T1 ref & T2 ref) | U tag), U8) | None)`, can still be traced as `ref`; issue #7992 tracks that case. In a program that uses a generic type with both `iso` and `iso^` (or `trn` and `trn^`) in its type arguments, such as both `G[String iso]` and `G[String iso^]`, the collector can still trace such an object as `ref`. Issue #8005 tracks that case.

## Fix `this->` viewpoints in lambda types

Previously, `ponyc` failed to compile or misadapted `this->` viewpoints in lambda types in several positions and enclosing types:

- When `this->` appeared in a lambda type's own type-parameter constraint or default (such as `{[B: Array[this->String ref] #read](B)} val` or `{[B = this->String ref](): B} val`), `ponyc` adapted `this->` against the lambda's own receiver instead of the enclosing method's receiver.
- When a nested lambda type using `this->` appeared inside another lambda type's type parameters (such as `{[B: {(): this->String ref} val](B)} val`), `ponyc` either adapted `this->` against the outer lambda type's receiver or failed to compile with `can't reuse name '$This'`.
- When a lambda type referenced an enclosing method type parameter whose constraint used `this->` (including recursive constraints such as `fun box f[B: {(B): this->String ref} val]()`), `ponyc` failed to adapt `this->` to the enclosing method's receiver in that constraint.
- When a lambda type using `this->` appeared inside a `struct`, an `actor`, a type with a non-`ref` default capability (such as `class val`, `class box`, `class iso`, `class tag`, `trait val`, `interface tag`, or `primitive`), a `fun box` method of an object literal, or a `box` lambda literal, `ponyc` failed to compile the lambda type.

`ponyc` now compiles these lambda types and adapts `this->` to the enclosing receiver in all of these positions and enclosing types.

## Fix GC tracing of the struct a NullablePointer points to

The garbage collector traced the struct that a non-null `NullablePointer[A]` points to as `A`, and ignored the `NullablePointer`'s own capability. A `NullablePointer[S ref] tag`, which an actor can send to another actor, had its `S` traced as `ref`, so the receiving actor's collector read the fields of a struct that another actor could be changing.

```pony
struct S
  var c: C = C
  new create() => None

class C

actor Owner
  let _s: S ref = S

  new create(main: Main) =>
    main.take(NullablePointer[S ref](_s))

actor Main
  var _np: NullablePointer[S ref] tag = NullablePointer[S ref].none()

  new create(env: Env) =>
    Owner(this)

  be take(np: NullablePointer[S ref] tag) =>
    _np = np
```

Now an actor that holds a `NullablePointer[S ref] tag` no longer reads the struct's fields during garbage collection. A `NullablePointer` that code can only read through, such as a `NullablePointer[S ref] val`, has its struct traced as immutable.

## Fix a false "not assigned" error caused by code that can't run

When the compiler checked that a local variable is assigned, a `break`, `return`, or `error` in a clause that can't run, such as the `until` condition of a `repeat` loop whose body always leaves the method, still counted as a way out of the code around it. That could make the compiler report the local as not assigned on a path that never runs, or crash:

```pony
actor Main
  new create(env: Env) => f(true)

  fun f(c: Bool): U8 =>
    var x: U8
    while true do
      repeat
        x = 1
        return x
      until
        if c then return 0 else true end
      end
    else
      x = 2
      return x
    end
```

This program now compiles. The same change means that when every path that can run leaves a method or block with a local unassigned, code after those paths no longer counts as assigning it. The compiler now rejects a method like this one:

```pony
actor Main
  new create(env: Env) => f()

  fun f() =>
    var k: U8
    try
      return
    then
      None
    end
    k = 1
```

The `try` returns on every path, so `k = 1` can't run and `k` is never assigned. Assign the local before the paths that leave, and remove the code that can't run:

```pony
  fun f() =>
    var k: U8 = 1
    try
      return
    then
      None
    end
```

## Fix GC tracing of tuples held through union types

When a tuple was held through a union type that includes tuple types or interfaces, such as `((T tag, None) | Any val)`, an actor's garbage collector could read the fields of an object inside it that another actor was still changing, which could crash the program. It could also free objects that code could still reach.

For example, here `B` only ever holds the `C` as `T tag`, but its collector read the fields of the `C` while `Main` kept replacing them:

```pony
trait T

class C is T
  var s: Array[U8] iso = recover Array[U8] end

actor B
  var _held: ((T tag, None) | Any val) = None

  be take(x: ((T tag, None) | Any val)) =>
    _held = x

actor Main
  var _c: C iso = C

  new create(env: Env) =>
    B.take((_c, None))
    replace()

  be replace() =>
    _c.s = recover Array[U8] end
    replace()
```

Programs like this one no longer crash or free objects that are still in use. Sending or collecting a value whose type is a union of many tuple types is also faster.

## Fix `consume <cap>` keeping the viewpoint of a viewpoint-adapted type

Consuming a value to a capability, as in `consume box x`, gave a type that still depended on a viewpoint when the type of `x` was viewpoint-adapted through a type parameter or `this`. For `x` of type `T->String ref`, `consume box x` had the type `T->String box`, not `String box`. The compiler then rejected the value where the exact type matters, such as a type argument:

```pony
class BoxedString
  var s: String ref = String
  fun box get(): this->String ref => s

primitive Example
  fun to_array[T: BoxedString #read](b: T): Array[String box] =>
    let x = b.get()
    let y = consume box x
    let arr = [y]
    arr
```

The compiler reported that `Array[T #read->String box]` has different type arguments than `Array[String box]`. This program now compiles: `consume box x` has the type `String box`.

The compiler still checks the requested capability against the capability the viewpoint gives the value, for every capability `T` or the receiver can have. `consume val x` and `consume ref x` remain errors in the example, because `x` can be a `String box`. One more consume now compiles: a value of type `val->T` can be consumed to `val` when `T` is a type parameter constrained to `ref`.

Two kinds of code that compiled before no longer compile. The first is code that relied on the old type. Before:

```pony
fun f[T: BoxedString #read](b: T): T->String box =>
  let x = b.get()
  consume box x
```

After:

```pony
fun f[T: BoxedString #read](b: T): String box =>
  let x = b.get()
  consume box x
```

`String box` isn't a `T->String box` when `T` is `val`.

The second is a `consume` to a capability that a view through an `iso` or a `trn` doesn't have. When a field's type is a type parameter constrained to `ref`, a read through an `iso` that is still in use is a `tag`, and a read through a `trn` is a `box`. Before, this compiled, and `consume ref x` had a type that still carried the viewpoint:

```pony
class Counter
class Cell[A: Counter ref]
  var item: A
  new create(a: A) => item = a

primitive Example
  fun f[A: Counter ref](c: Cell[A] iso) =>
    let x = c.item
    let y = consume ref x
```

`consume ref x` and `consume box x` through the `iso` are now errors, as is `consume ref x` through a `trn`. `consume tag x` through the `iso` and `consume box x` through the `trn` compile:

```pony
primitive Example
  fun f[A: Counter ref](c: Cell[A] iso): Counter tag =>
    let x = c.item
    consume tag x
```

## Fix compiler crash on a number literal operator whose right operand jumps away

The compiler crashed when a number literal was the left operand of an operator, or the receiver of a method call, and the right operand or argument was an expression that always jumps away, such as a `return` or an `error`:

```pony
actor Main
  new create(env: Env) =>
    f()

  fun f(): U32 =>
    1 + (return 1)
```

The compiler now reports "an argument can't be an expression that jumps away with no value", the same error as when the left operand has a type, as in `U32(1) + (return 1)`.

## Tracing a boxed tuple from C is no longer guaranteed to trace its elements

C code that traces Pony objects through `pony_traceknown`, `pony_traceknown_routed`, `pony_traceunknown` or `pony_traceunknown_routed` could pass a boxed tuple, such as a tuple held as an `Any val`, with a mutable or immutable mode, and the runtime traced the tuple's elements. That trace is no longer guaranteed to reach the elements: it can keep only the box alive, and a debug runtime can abort on a mutable or immutable trace of a boxed tuple that holds objects.

C code has no supported way to find a boxed tuple's elements, so C code that can be handed a boxed tuple must trace it as opaque. C code that holds the element objects itself, for example because Pony code passed them to it, keeps them alive by tracing each one. An element that is itself a boxed tuple is traced the same way: as opaque, with each of its own elements traced.

Before, C code could keep a tuple's elements alive by tracing the box:

```c
pony_traceunknown_routed(ctx, box, PONY_TRACE_IMMUTABLE);
```

Now it traces the box as opaque and each element object itself:

```c
pony_traceunknown_routed(ctx, box, PONY_TRACE_OPAQUE);
pony_traceunknown_routed(ctx, element, PONY_TRACE_IMMUTABLE);
```

## Fix File.dispose dropping queued writes and misreporting write errors

`File.dispose` previously skipped flushing queued writes whenever `errno()` was not `FileOK`, such as after reading to the end of a file (`FileEOF`) or after an earlier error on a still-open file. Those queued writes were discarded when the file closed.

In addition, when flushing queued writes inside `File.dispose` failed with a write error, `File.dispose` overwrote `errno()` with `FileBadFileNumber` instead of reporting the write error.

`File.dispose` now flushes queued writes regardless of prior `errno()` state and preserves the write error in `errno()` when flushing fails.

## Name the field in errors for assigning a `let` or `embed` field

The compiler used one message, "can't assign to a let or embed definition more than once", for two different mistakes, and two more messages for a loop. None of them named the field. When a method that isn't a constructor assigned a `let` field once, the error said "more than once", which pointed at the wrong problem.

Each mistake now has its own message that names the field:

| Mistake | Before | After |
|---|---|---|
| Assigning a `let` or `embed` field outside a constructor | `can't assign to a let or embed definition more than once` | `can't assign to let field 'f' outside a constructor` |
| Assigning it again in a constructor | `can't assign to a let or embed definition more than once` | `can't assign to let field 'f' more than once`, with an Info line at an earlier assignment: `'f' may already be assigned here` |
| Assigning it in a loop's condition or body in a constructor | `can't assign to a let field in a loop` (`can't assign to an embed field in a loop` for an `embed` field) | `can't assign to let field 'f' in a loop` |

An `embed` field gets the same messages with "embed field".

```pony
class C
  let f: U32 = 0

  fun ref g() =>
    f = 1  // can't assign to let field 'f' outside a constructor
```

The errors for assigning a `let` or `embed` field outside a constructor, or again in a constructor, now come after type checking, so `ponyc --pass=expr` and pony-lint no longer report them, and the second error "left side must be something that can be assigned to" that followed them is gone. When a program also has an error that the compiler finds earlier, such as a type error, the compiler reports that error and doesn't report these errors until you fix it. An object literal's field initialiser that assigns an earlier field is still reported before type checking, with that second error.

## Fix File.read and File.read_string returning uninitialized memory on read error

When a read failed, `File.read` returned an `Array[U8]` containing the requested number of uninitialized bytes instead of an empty array, and `File.read_string` returned a `String` containing uninitialized bytes covering its entire allocated buffer. On a failing `File`, `FileLines` returned lines of uninitialized memory or looped indefinitely instead of stopping on the error.

`File.read` and `File.read_string` now return an empty `Array[U8]` or `String` when a read fails, with `errno()` set to the error, and `FileLines` stops on read errors.

## Require an unguarded declaration in a trait or interface with `iftype` specializations

A trait or interface could declare an `iftype` specialization of a method without an unguarded declaration of that method. `ponyc` now rejects such a trait or interface. Every type that declares or inherits a specialization of a method must also declare or inherit an unguarded declaration of the method. This rule now includes traits and interfaces.

This program compiled before:

```pony
trait Sizer[A: Any val]
  fun size(): USize iftype A <: U8 => 1

class Bytes is Sizer[U8]
```

`ponyc` now rejects `Sizer`: "'size' has an iftype specialization but no default method (without a guard)". To fix it, add the unguarded declaration to the trait or interface, with or without a body:

```pony
trait Sizer[A: Any val]
  fun size(): USize
  fun size(): USize iftype A <: U8 => 1

class Bytes is Sizer[U8]
```

The trait or interface can also inherit the unguarded declaration from a trait or interface that it lists after `is`:

```pony
interface HasSize
  fun size(): USize

trait Sizer[A: Any val] is HasSize
  fun size(): USize iftype A <: U8 => 1

class Bytes is Sizer[U8]
```

## Fix false "all fields must be defined" errors for early returns from constructors

The compiler rejected some constructors in which every field is assigned by the time an early return leaves the constructor, counting the `then` clauses that the return runs. It reported "all fields must be defined before constructor returns" for a return after a `match` that covers every case without an `else`, for a return after a `repeat` loop whose condition assigns the missing field, for a return in or after a `try` with a `then` clause whose body assigns the field and can't raise an error, for a return whose missing fields a `then` clause assigns, and for some returns in, through or after nested `then` clauses. For a return in a `repeat` loop's condition that runs a `then` clause, it reported "field left undefined in constructor" even when the loop body assigns the field before its `continue`.

This constructor failed with that error at the `return`:

```pony
class C
  var f: U8

  new create(u: (U8 | String), b: Bool) =>
    match u
    | let a: U8 => f = 1
    | let s: String => f = 2
    end
    if b then return end
```

It now compiles. Each return that leaves a field undefined still gets the error.

The compiler now reports this error after type checking, so `ponyc --pass=expr` and pony-lint no longer report it. When a program also has an error that the compiler finds earlier, such as a type error, the compiler reports that error and doesn't report this one until you fix it.

## Fix ProcessMonitor dropping stdout reads shorter than expect

After calling `ProcessMonitor.expect(qty)`, any stdout read that returned fewer than `qty` bytes was discarded instead of held until `qty` bytes arrived.

`ProcessMonitor` now buffers partial stdout reads until `qty` bytes are available and delivers `qty`-byte chunks to `ProcessNotify.stdout`. `ProcessMonitor` preserves buffered stdout data across interleaved stderr output, and lowering `expect` (or setting it to `0`) delivers buffered bytes that satisfy the new size.

## Fix File.read(0) and File.read_string(0) setting FileEOF

Calling `File.read(0)` or `File.read_string(0)` on an open file set `errno()` to `FileEOF` even when unread data remained, and on Windows `File.read(0)` could trigger the C runtime invalid-parameter handler. Iterating over `FileLines(file, 0)` also yielded 0 lines from non-empty files.

`File.read(0)` and `File.read_string(0)` now return an empty `Array[U8]` or `String` without changing `errno()`. `FileLines` now clamps `min_read_size` to at least `1`, so iterating over `FileLines(file, 0)` yields all lines in the file.

## Fix Directory.open not raising an error when opening fails

On Linux and BSD, `Directory.open` returned an unusable `Directory` instead of raising an error when the target did not exist, was not a directory, or could not be opened.

`Directory.open` now raises an error when opening the target directory fails on Linux and BSD, matching macOS and Windows.

## Fix File.position and File.size returning USize.max_value() on seek error

When seeking failed on an open `File` (such as a non-seekable descriptor), `File.position()` and `File.size()` returned `USize.max_value()` instead of `0`.

`File.position()` and `File.size()` now return `0` and set `errno()` when seeking fails.

## Fix `Directory.open_file` and `Directory.create_file` error and directory handling across platforms

On macOS and Windows, `Directory.open_file` and `Directory.create_file` returned an invalid `File` without raising an error when opening or creating failed, diverging from Linux and the BSDs. Both methods now raise an error on failure on every platform.

On Linux and the BSDs, `Directory.open_file` returned a `File` for subdirectories and for symlinks to directories, and opened named pipes, blocking indefinitely when the pipe had no writer. `Directory.open_file` now raises an error on every platform when the target is a directory or a named pipe, including a named pipe that has a writer.

## Fix `File.open` blocking forever when a named pipe replaces the file

`File.open` checks that its path is not a directory or a named pipe before it opens it. If another process replaced the file with a named pipe between that check and the open, the open blocked until a writer appeared, which could be forever. On Linux, macOS and the BSDs, `File.open` now rejects the named pipe with `FileError` instead of blocking. `OpenFile` also returns `FileError` in this case, and `Directory.open_file` on macOS raises an error.

On these platforms `File.open` no longer waits inside the open. On Linux, opening a file that another process holds a lease on now returns `FileError` instead of waiting for the lease to break. Opening a device that waits until it is ready now returns at once. Reads from the opened file still block as before.

## Fix `Directory.set_time_at` and `Directory.touchat` checking the wrong capability

`Directory.set_time_at` and `Directory.touchat` required the `FileChown` capability instead of `FileTime`. On every platform, a `Directory` with `FileTime` but without `FileChown` could not change timestamps. On Linux, OpenBSD, and DragonFly BSD, a `Directory` with `FileChown` but without `FileTime` could change them.

Both methods now require `FileTime`, like `FilePath.set_time`. They still require `FileLookup`. If you restrict a `Directory`'s capabilities and call `set_time_at` or `touchat`, include `FileTime`.

## Fix `File.create` emptying an existing file

`File.create` and `CreateFile` are documented to keep the contents of a file that already exists. They emptied the file instead if the `FilePath` lacked the `FileStat` capability, or if another process created the file after `File.create` checked whether it existed. `Directory.create_file` on macOS and Windows could also empty a file that another process created in that window. These calls now always keep existing contents.

To replace an existing file's contents, call `set_length(0)` on the `File` after opening it. This requires the `FileTruncate` capability.

## Fix `File.create` reporting an error for a file it opened

When the `FilePath` lacked both the `FileCreate` and `FileStat` capabilities, `File.create` opened an existing file but still reported `FileError`. `CreateFile` then returned the error and dropped the open file. `File.create` now opens an existing file without error when the `FilePath` lacks `FileCreate` and `FileStat`. Without `FileCreate`, it still reports `FileError` for a file that doesn't exist and doesn't create it.

## Fix `Path.rel` hanging on Windows

On Windows, `Path.rel` looped forever when its two arguments became the same path after being made absolute, such as `Path.rel("sub", Path.join(Path.cwd(), "sub"))`. It now returns `"."`.

## Fix writing a buffer of 2 GiB or more to a `File` on Windows

On 64-bit Windows, writing or queuing a single buffer of 2 GiB or more to a `File` passed a wrong byte count to the C runtime. Depending on the size, the write could fail, write only part of the data, or end the program. `File` now writes such a buffer in chunks of less than 2 GiB.

## Fix `ProcessMonitor` pipe reads and writes of 4 GiB or more on Windows

On 64-bit Windows, the pipes behind `ProcessMonitor` cut byte counts down to 32 bits without clamping them. If a pending read or write was an exact multiple of 4 GiB, the count wrapped to 0. A read of 0 bytes looked like end of output and closed the child's stdout. A write of 0 bytes made no progress and kept retrying. For example, `ProcessMonitor.expect(1 << 32)` with the default notifier could trigger the read case. The counts are now clamped before they are cut down.

## Fix `FilePath.from` accepting a path on another volume

`FilePath.from` accepted a result on a different volume when its text started with the base path. On Windows, from a base of `/`, a `path'` such as `//host/share/file` or `\\?\C:\file` produced a `FilePath` on another volume, outside the base. `FilePath.from` now rejects a result on a different volume from its base.

On Linux, macOS and the BSDs, a `path'` that starts with exactly two slashes, such as `//foo/bar` from a base of `/`, is now also an error. It used to produce a `FilePath` for `/foo/bar`. Use a single leading slash instead.

## Fix auto-recovery accepting `box` method calls on `iso` fields in `box` methods

In a `box` method, an `iso` field is a `tag`, so the method can't call the field's `box` methods. The compiler accepted such a call anyway when it had no arguments and its result wasn't used:

```pony
class Counter
  var count: U64 = 0
  fun box check() => None

class Holder
  let counter: Counter iso = recover Counter end

  fun box f() =>
    counter.check()
```

The compiler now rejects this call. In a `ref` method, the field is an `iso`, and the call still compiles:

```pony
  fun ref f() =>
    counter.check()
```

A lambda's method is `box` by default, so the compiler also rejects this call on a captured `iso`:

```pony
{()(counter = consume counter) => counter.check() }
```

Put `ref` before the lambda's parameters instead. The lambda then no longer fits a type whose method is `box`, such as `{()}`:

```pony
{ref()(counter = consume counter) => counter.check() }
```

Generic code had the same problem with a viewpoint that can be `box->iso` or `iso->box`. Examples are `A->Counter iso` with `A: Any #read`, `iso->B` with `B: Counter #read`, and `A->B` with `A: Any iso` and `B: Counter box`. Such a value can be a `tag` for an object that another actor is changing, so an accepted call could read the object while the other actor changed it. The compiler now rejects those calls too.

A few safe generic calls are also rejected. With `B: (Counter ref | Counter val)`, `iso->B` can never be a `tag`, but the compiler checks `B` as if it could also be `box`, so it rejects a `box` method call on that value.

## Create new files with mode 0666 before the umask on every platform

`File.create` and `CreateFile` created new files with mode `0644` before the umask, while `Directory.create_file` on Linux and the BSDs used `0666`. With a umask of `002`, the same program made group-writable files through one call and not the other. Both now use `0666`, less the umask, on every POSIX platform. With the common umask of `022`, new files are still `0644`. Windows is unchanged.

If your program runs with a umask of `002` or `000`, files it creates with `File.create` or `CreateFile` are now writable by the group or by everyone. To restrict a file, call `chmod` with a `FileMode` such as `FileMode .> private()`.

## Fix `.>` letting you change a `val` after a `fun trn` call on an `iso`

A `fun trn` method can consume `this` and store it as a `val`. After you called such a method with `.>` on an `iso` that nothing else refers to, the compiler still let you call `ref` methods on the object. That could change an object that other code holds as a `val`:

```pony
class Counter
  var count: U64 = 0
  fun trn freeze(out: Array[Counter val] ref) => out.push(consume this)
  fun ref increment() => count = count + 1

actor Main
  new create(env: Env) =>
    let frozen = Array[Counter val]
    (recover iso Counter end)
      .>freeze(frozen)
      .>increment()
```

The compiler now rejects the call to `increment`. After a `fun trn` method, the chain gives a `box`, as it already did for a `trn`. You can still call `box` methods on it. If you need to change the object, do that before the `fun trn` call:

```pony
    (recover iso Counter end)
      .>increment()
      .>freeze(frozen)
```

In generic code, a chain through a `fun trn` method on an `A: Counter trn` now gives an `A box`, and a chain through a `fun iso` method on an `A: Counter iso` gives an `A tag`. A lambda can now capture the result of such a chain.

Some code that keeps the result of such a chain from an `iftype` in a variable no longer compiles. In this example, `touch` is a `fun trn` method. After the `iftype`, `B` could be a `ref`, and a `box` isn't a `ref`:

```pony
  fun f[A: Counter trn, B: Counter #any](x: A): (B! | None) =>
    let y = iftype A <: B then (consume x).>touch() else None end
    y
```

Return the `iftype` directly, or use `Counter box` in place of `B!`:

```pony
  fun f[A: Counter trn, B: Counter #any](x: A): (B! | None) =>
    iftype A <: B then (consume x).>touch() else None end
```

## Fix `Directory.rename` failing on FreeBSD

On FreeBSD, `Directory.rename` failed when the target path resolved through the target directory, which is the normal case. Capsicum limits each directory's descriptor to the rights its capabilities grant, and Pony never granted the right to rename into a directory. A `Directory` with `FileCreate` now grants it, matching what `Directory.rename` already requires of the target directory.

## Fix compiler crash on `addressof` a generic method inside generic code

The compiler crashed when a program took the address of a generic method and a type argument of that method used a type parameter of the enclosing method or type:

```pony
use @register[None](callback: Pointer[None])

class val Box
  fun id[A: Any val](a: A): A => a

primitive Caller
  fun register[A: Any val](b: Box) =>
    @register(addressof b.id[A])

actor Main
  new create(env: Env) =>
    Caller.register[U8](Box)
```

The crash also happened when the type argument was left out and the default that replaced it used one of those type parameters, and when a type argument in a `box` method used `this->`, as in `addressof b.id[this->Array[U8] ref]`. These programs now compile.

## Fix string literal folding changing calls to `add` and `add_partial`

The compiler joins adjacent string literals in a `+` chain, so `x + "a" + "b"` makes one call with `"ab"` instead of two. It did this without checking that `x` was a `String`. For any other type with an `add` method that takes a `String`, your program made one call where you wrote two:

```pony
class Log
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  fun ref add(s: String): Log =>
    _out.print(s)
    this

actor Main
  new create(env: Env) =>
    Log(env.out) + "a" + "b"
```

This program printed `ab`. It now prints `a` and `b` on separate lines. The same problem affected explicit calls such as `Log(env.out).add("a") + "b"`, including calls with named arguments. It also affected `+?`: `x +? "a" + "b"` made one `add_partial("ab")` call, so an error that `add_partial("a")` raises never happened.

The compiler now joins string literals only in a chain of `+` operators on a `String`, where the result is the same. `x + "a" + "b"` still makes a single call when `x` is a `String`. For any other type, your program makes each call that you wrote. An explicit `add` call is never joined.

Some programs that compiled because of this bug are now rejected. `"a" +? "b"` is an error because `String` has no `add_partial` method. Use `+` instead:

```pony
// Before
let s = "a" +? "b"

// After
let s = "a" + "b"
```

`x + "a" + "b"` is an error when the result of `x + "a"` has no `add` method that takes a `String`. To pass the joined literals in one call, put them in parentheses:

```pony
// Before
x + "a" + "b"

// After
x + ("a" + "b")
```

## Fix `.>` using one member's method for a whole intersection or union

Members of an intersection or a union can have the same method with different receiver capabilities. When you called one with `.>` on an `iso` or `trn` that nothing else refers to, the compiler used one member's method to work out the type of the result and ignored the others. On an intersection, the result could depend on the order of the members:

```pony
interface I1
  fun ref m() => None
  fun box p1() => None

interface I2
  fun trn m() => None
  fun box p2() => None

primitive P
  // Compiled before
  fun f(x: (I1 iso & I2 iso)): (I1 ref & I2 ref) => (consume x).>m()
  // Didn't compile
  fun g(x: (I2 iso & I1 iso)): (I1 ref & I2 ref) => (consume x).>m()
```

Now the chain uses every member's method that the call can use. When nothing else refers to the `iso` or `trn`, the result has the strongest capability that all of those methods allow. In the example that's a `box` in both orders, so neither `f` nor `g` compiles. To fix `f`, use the result as a `box`:

```pony
  fun f(x: (I1 iso & I2 iso)): (I1 box & I2 box) => (consume x).>m()
```

A type parameter constrained by an intersection can have a capability that only one member's method accepts. In this example `A` can be a `tag`, and only the method of `Tags` accepts a `tag`. The type of the result has to be right for every capability that `A` can have, so it's now an `A tag`:

```pony
class Z

interface Tags
  fun tag m(z: Z ref) => None

interface Refs
  fun ref m(z: Z ref) => None
  fun box p() => None

primitive T[A: (Tags #any & Refs #any)]
  // Was A^, now A tag
  fun f(x: A, z: Z ref): Any tag => (consume x).>m(z)
```

To keep the `A^`, call the method and then consume the variable:

```pony
  fun f(x: A, z: Z ref): A^ =>
    x.m(z)
    consume x
```

On a union, each member's own method now decides that member's type. Some members get a stronger type than before and some get a weaker one:

```pony
class Z

class A
  fun ref m(z: Z ref) => None
  fun ref keep(z: Z ref) => None

class B
  fun box m(z: Z ref) => None
  fun ref keep(z: Z ref) => None

class C
  fun tag m(z: Z ref) => None
  fun ref keep(z: Z ref) => None

primitive Q
  // Was (A ref | B ref)
  fun f(x: (A iso | B iso), z: Z ref): (A ref | B box) => (consume x).>m(z)
  // Was (A ref | C ref)
  fun g(x: (A iso | C iso), z: Z ref): (A ref | C iso^) => (consume x).>m(z)
```

A stronger type can also stop code from compiling. In `h` below, a `y` without a written type is now an `(A ref | C iso)`. You can't call a `fun ref` method on an `iso` with a `ref` argument, so `y.keep(z)` is an error. Write the type you want to use:

```pony
  fun h(x: (A iso | C iso), z: Z ref) =>
    // Before: let y = (consume x).>m(z)
    let y: (A ref | C ref) = (consume x).>m(z)
    y.keep(z)
```

You also get an error now for `.>` on an intersection when any member's method is a bare method. Before, that depended on the order of the members.

## Fix crashes and wrong arguments for some pairs of methods

ponyc could treat two different methods as one. A call could then pass the wrong arguments, which could segfault the program, or ponyc itself crashed.

This program segfaulted. The two traits declare different parameters for `f`, and calls through one of them passed the arguments the way the other one expects:

```pony
trait tag T1
  be f(a: (None | String | Array[U8] val), b: I32, c: String)

trait tag T2
  be f(a: I32, b: String, c: (None | String | Array[U8] val))

actor A is (T1 & T2)
  be f(a: Any val, b: Any val, c: Any val) => None

actor Main
  new create(env: Env) =>
    let t1: T1 = A
    t1.f("a", 1, "c")
    let t2: T2 = A
    t2.f(2, "b", "c")
```

ponyc crashed on a type with either of these pairs of methods, if the program called both:

- A generic method, such as `fun f[A](x: U8)`, and a method whose name looks like the generic one with a type argument, such as `fun f_U8_val(x: U8)`.
- A method such as `fun val f(x: U8)` and a bare method whose name starts with the capability, such as `fun @val_f(x: U8)`.

A method could also get the wrong tuple if its type has two traits that declare a parameter as different tuple types, and one of those types is or contains a tuple of 21 or more elements.

If you use runtime tracing, the name of a generic behavior now has two underscores before its type arguments: `f__U8_val`, where it was `f_U8_val`.

## Fix some crashes and wrong values when a type implements a trait's method with a different signature

A type can implement a method of a trait or interface with a method that accepts more types. It can also implement two traits that declare different parameters for one method, if its own method accepts both.

Sending a message to an actor through a trait could segfault the program if two traits declared a behavior's parameter as two classes with different fields:

```pony
class Foo
  let n: U64 = 1
  let s: String = "foo"

class Bar
  let s: String = "bar"
  let n: U64 = 1

trait tag T1
  be f(a: Foo iso)

trait tag T2
  be f(a: Bar iso)

actor A is (T1 & T2)
  be f(a: (Foo iso | Bar iso)) => None
```

It could also segfault with one trait, if the trait declared the parameter as a union of tuples and the actor's behavior took a tuple. These messages now arrive correctly.

ponyc could crash if an actor used a `fun tag` to implement a trait's behavior that takes parameters. Such a program now compiles.

A method could return a wrong value if one trait declared two parameters as `iso`, another declared them as `ref`, and the type's own method accepted a wider type for some other parameter, like `n` here:

```pony
class Foo
  var v: U64 = 0

trait T1
  fun ref f(a: Foo, b: Foo, n: U8): U64

trait T2
  fun ref f(a: Foo iso, b: Foo iso, n: U8): U64

class C is (T1 & T2)
  fun ref f(a: Foo, b: Foo, n: Any val): U64 =>
    a.v = 1
    b.v = 2
    a.v
```

If you called `f` through `T1` with one object for both `a` and `b`, it could return `1`. It now returns `2`.

## Require a constructor when a program uses a type as a value

Using a type as a value, as in `T` or `T(...)`, calls the type's constructor `create`. So does `T.f()`, unless `f` is itself a constructor or a bare function. If `create` was a bare function (`fun @create`), `ponyc` called that function and used its result. `T.f()` then called `f` on the result and not on a `T`. This program printed `42`:

```pony
class T
  new make() => None
  fun @create(): U8 => 42
  fun string(): String => "from T"

actor Main
  new create(env: Env) =>
    env.out.print(T.string())
```

`ponyc` now reports "create is not a constructor on this type", as it already did for any other `create` that isn't a constructor. `T.create()`, `T~create()` and `addressof T.create` still work. To call the bare function, write `T.create()`. To make a `T`, call one of its constructors, as in `T.make()`.

Before:

```pony
class T
  new make() => None
  fun @create(): U8 => 42

actor Main
  new create(env: Env) =>
    let n: U8 = T
    env.out.print(n.string())
```

After:

```pony
class T
  new make() => None
  fun @create(): U8 => 42

actor Main
  new create(env: Env) =>
    let n: U8 = T.create()
    env.out.print(n.string())
```

## Fix segfaults and failed matches with traits and interfaces for some type and method names

A call to a method through a trait or interface could segfault. In a `match`, a case for a trait or interface could fail to match a value whose type implements that trait or interface. The program compiled without an error.

Whether this happened depended on the names of the types and methods in the program. A program with one trait and six small classes could segfault, and then work after you renamed a class. Adding a type somewhere else in the program could also cause the problem or hide it.

ponyc no longer misses a type or a method because of its name.

## Fix named arguments going to the wrong parameters on intersection types

When the members of an intersection type had a method with the same parameters under different names, a call with named arguments used the names from one member and ignored the rest. Which member it used could depend on the order you wrote them in, so the arguments could go to the wrong parameters without an error:

```pony
interface Resize
  fun apply(width: U32, height: U32): U32
interface Scale
  fun apply(height: U32, width: U32): U32

primitive Example
  fun a(x: (Resize & Scale)): U32 => x(where width = 1, height = 2) // passed (1, 2)
  fun b(x: (Scale & Resize)): U32 => x(where width = 1, height = 2) // passed (2, 1)
```

Both calls are now errors. You can pass an argument by name only when the methods that the call could use agree on it: each one that has a parameter in that position gives it that name, and none of them has that name in another position. Pass the arguments by position instead:

```pony
primitive Example
  fun a(x: (Resize & Scale)): U32 => x(1, 2)
```

The same rule applies to these forms, which could also pass arguments to the wrong parameters:

* Calling a constructor through a type parameter, such as `A(where width = 1, height = 2)`.
* Setting a value with `x(i) = v`, which passes `v` as the argument `value`.
* Partial application. When the members disagree about a parameter's name, the result of `x~apply()` only takes that parameter by position.
* Calling a method in an `iftype` branch. In `iftype A <: Circle`, where `A` is constrained by the trait `Shape`, a call on an `A` could use the method from either type. If `Circle` renames a parameter of a method in `Shape`, pass that argument by position.
* Calls on a union with explicit type arguments, such as `x.f[U8](where a = 1)`, and calls on a union inside an intersection, such as `((A | B) & C)`. Other calls on unions already had this check.

A call with named arguments on a union now only needs the members to agree on the names that it uses. Before, it failed when any parameter had different names, even one that the call passed by position or left out.

## Require inherited method annotations to agree

A type can inherit one method from two traits or interfaces. If the two declared the method with different annotations, such as `\noalloc\` on only one of them, `ponyc` didn't report it. For `\noalloc\`, only the first one after `is` counted, so swapping the two could change whether a program compiled:

```pony
trait A
  fun \noalloc\ f(): U8

trait B
  fun f(): U8 => 1

// Compiled.
primitive C is (A & B)

// Didn't compile.
primitive D is (B & A)
```

`ponyc` now reports an error for both. This applies to `\noalloc\`, `\inline\`, `\noinline\`, `\nomutate\`, `\mutate_only\`, `\mutate_except\` and to annotations of your own. The order in which you list annotations or mutation categories doesn't matter.

To fix the error, declare the method in the type itself:

```pony
primitive C is (A & B)
  fun \noalloc\ f(): U8 => 1
```

You can't put `\noalloc\` on an interface's method. So a type that inherits a `\noalloc\` method from a trait, and the same method from an interface, always has to declare it.

You can also get the error if you list a trait next to a trait that already provides it, and the second one declares the method again with different annotations. Remove the first one from the list.

`\nodoc\` is the exception. It now only applies to the trait or interface method that you write it on, and never causes this error. The generated documentation of a type now includes the methods it inherits from a trait or interface that marks them `\nodoc\`.

## Fix wrong code when a type alias is declared after code that depends on it

`ponyc` reduced `type ReadC is (C ref | C box)` to `C box`, because `C ref` is a subtype of `C box`. When such an alias was declared after code that depended on it, `ponyc` could treat it as the longer union in some places and as `C box` in others. A program that compiled could then crash, use a wrong value, or modify a `val`:

```pony
class C
  var n: U32 = 1

actor Main
  new create(env: Env) =>
    let v: C val = recover val C end
    let w: C ref = P[C ref].f(v)
    w.n = 99
    // Printed 99. Now the program is rejected.
    env.out.print(v.n.string())

type ReadC is (C ref | C box)

primitive P[A: ReadC]
  fun f(b: C box): A => b
```

Where you declare an alias like `ReadC` no longer changes what a program means. Some programs that `ponyc` rejected because of where an alias was declared now compile.

## Fix `iftype` method specializations in object literals

An object literal couldn't define a method that has `iftype` specializations. `ponyc` accepted the literal and then rejected any call to the method:

```pony
actor Main
  new create(env: Env) =>
    let o = object
      fun name[A: Any val](): String => "other"
      fun name[A: Any val](): String iftype A <: U8 => "U8"
    end
    env.out.print(o.name[U8]())
```

```
main.pony:7:20: couldn't find 'name' in anonymous type
```

When the literal provided a trait or interface that declares the method without a body, the literal was rejected with "no body found for method 'name'".

When the trait or interface had a body for the method, `ponyc` didn't report an error. It ignored the literal's methods and used the trait's:

```pony
trait val Named
  fun name[A: Any val](): String => "trait"

actor Main
  new create(env: Env) =>
    let o = object val is Named
      fun name[A: Any val](): String => "other"
      fun name[A: Any val](): String iftype A <: U8 => "U8"
    end
    env.out.print(o.name[U8]())
```

This printed `trait`. It now prints `U8`, and the first program compiles and prints `U8` too.

`ponyc` now also checks these methods the way it checks a class's methods. A parameter or local in the literal can't have the same name as the method, and the methods must match the trait or interface that the literal provides. Some literals that compiled before are now rejected for one of those reasons. A literal also now matches an interface that declares the same methods, even when the literal doesn't list it, so a `match` can take a different case.

## Fix ponyc crashing or hanging on some intersection and union types

A call through an intersection type could make `ponyc` crash or never finish. It happened when another type in the program implemented only one member of the intersection, and its version of the method couldn't be used for that call:

```pony
trait val A
  fun f(x: U8): String

trait val B
  fun f(x: (U8 | None)): String

class val Both is (A & B)
  fun f(x: (U8 | None)): String => "both"

class val OnlyA is A
  fun f(x: U8): String => "only a"

actor Main
  new create(env: Env) =>
    go(env, Both)
    later(env)

  fun go(env: Env, x: (B & A)) =>
    env.out.print(x.f(None))

  fun later(env: Env) =>
    let a: A = OnlyA
    env.out.print(a.f(1))
```

It could also happen when the members of the intersection declared different result types for the method, or when only one of them declared it partial. It also depended on the order of the calls. The program above compiled if you swapped the two calls in `create`. It now compiles either way.

The same thing happened with a value of a union of one number type, or of `Bool`, with different capabilities:

```pony
let x: (U8 ref | U8 val) = U8(1)
let y: U8 box = x
```

This compiles now too.

## Fix `\c_api\` functions that don't match the generated header

The C function for a method of a `\c_api\` type could have a different signature from the one in the header that `ponyc` writes. It happened when the program also called the method through a trait, an interface or a union in which the method has a different signature:

```pony
trait val Source
  fun next(x: U8): Any val

primitive \c_api\ Numbers is Source
  fun next(x: U8): U64 => x.u64() + 1

actor Main
  new create(env: Env) =>
    let s: Source = Numbers
    s.next(1)
```

The header declares `Numbers_next` with a `uint64_t` result, but the function could return a pointer to a boxed number instead. C then got an address where it expected the number. A parameter could also have a different type from the one in the header. If C can't use the trait's version of the method, for example because it's partial, the function could be missing, and the program didn't link.

Whether it happened depended on the name of the method and on its parameter and result types. The function now always has the signature of the type's own method.

## Fix `addressof` errors on methods whose signatures use type arguments

`ponyc` rejected some valid programs that take the address of a method whose signature uses type arguments.

The address of a generic method didn't fit an FFI parameter that gives the function's type, when the method's signature used its own type parameters:

```pony
use @register[None](callback: @{(Box box, U8): U8})

class Box
  fun same[A: Any val](a: A): A => a

actor Main
  new create(env: Env) =>
    let b: Box box = Box
    @register(addressof b.same[U8])
```

The address of some methods of an `Array` of structs was rejected with "a struct cannot be used as a type argument":

```pony
use @register[None](callback: Pointer[None])

struct Point

actor Main
  new create(env: Env) =>
    let points: Array[Point] = Array[Point]
    @register(addressof points.values)
```

In a generic class, the address of a method that returns a type like `this->A` was rejected with "only 'this', refcaps, and type parameters can be viewpoints" when you took it through some local variables and fields:

```pony
use @register[None](callback: Pointer[None])

class Holder[A: Any #read]
  let _value: A

  new create(value': A) =>
    _value = consume value'

  fun value(): this->A => _value

  fun setup() =>
    let self: Holder[A] box = this
    @register(addressof self.value)

actor Main
  new create(env: Env) =>
    Holder[String]("a").setup()
```

All of these compile now.

## Fix error when overriding an inherited behavior that has an `iftype` specialization

A class, struct or primitive can provide a trait with a behavior if it overrides the behavior with its own `fun tag`. If the trait also had an `iftype` specialization of the behavior, `ponyc` rejected that override, even when the type arguments made the specialization's guard always false or always true:

```pony
trait Pinger[A: Any val]
  be ping() => None
  be ping() iftype A <: U8 => None

class C is Pinger[U16]
  new create() => None
  fun tag ping() => None
```

This failed with `cannot add a behaviour (ping) to a class`. It now compiles.

If the type arguments don't decide the guard, as in `class C[B: Any val] is Pinger[B]`, the class also has to define `ping` with that guard. The error now points to the specialization that the class doesn't override.

## Fix different types getting mixed up because of package names

`ponyc` gives each type an internal name made from the name of its package and the name of the type. Two different types could get the same internal name, and then the program used one of them for both.

It could happen with a private type in one package and a type in a package with a similar name. `_C` in a package called `foo` and `C` in a package called `foo_` got the same name, so a call to one of them ran code of the other. It could also happen when a union, an intersection or a tuple was a type argument and a package had a name such as `u2`, `i2` or `t2`. A `match` could then take the wrong branch.

A private type in your program could have the same internal name as a private type in the standard library's `builtin` package. This valid program didn't compile:

```pony
primitive _ToString
  fun hello(): String => "hello"

actor Main
  new create(env: Env) =>
    env.out.print(_ToString.hello())
    env.out.print(U32(42).string())
```

All of these now work.

The internal names of types from packages look different because of this. A `$` now follows the name of the package, and it replaces each underscore in that name, so `collections_List` is now `collections$List` and `pony_test_PonyTest` is `pony$test$PonyTest`. A private type of `builtin` has `builtin$` in front. You can see these names in a debugger, in a runtime trace and in some error messages. If you use one in a sanitizer suppressions file, write `*` for each `$`, because a `$` ends a pattern there. Types of your own program and public types of `builtin` have the same names as before.

## Fix some `\noalloc\` violations going unreported depending on the order of calls

If a class implemented the same method of two traits, and only one of the two trait methods was `\noalloc\`, `ponyc` could miss an allocation in a call through that trait:

```pony
trait T1
  fun ref f(n: U128): U64

trait T2
  fun \noalloc\ ref f(n: U128): U64

class C is (T1 & T2)
  var last: Any val = None
  fun \noalloc\ ref f(n: Any val): U64 =>
    last = n
    1
```

A call to `f` on a `C` through `T2` allocates memory, because the `U128` has to be boxed to become an `Any val`. So a `\noalloc\` method can't make that call. Whether `ponyc` reported that in a release build depended on the order of the calls in the program. The order doesn't matter anymore.

Some programs that compiled before are now rejected because of this. To fix one, change the class's own method so that its parameters and result don't have to be boxed for a call through the trait. In the example, `C.f` can take a `U128`, and `last` can be a `U128` too, so that storing it doesn't allocate either.

The reverse could happen too. If a call went through an intersection of two traits, `ponyc` could report an allocation in a class that implemented only the trait without `\noalloc\`. It doesn't do that anymore.

## Require the same signature when a bare lambda is used as a bare lambda type

A bare lambda is a C function pointer, so nothing can convert the arguments or the result of a call to it. The compiler let you use a bare lambda where a bare lambda type with a different signature was expected, as it does for ordinary lambdas. When a type in one signature is passed as a machine word and the matching type in the other is passed as a pointer, the program crashed or failed to compile with an LLVM verification error:

```pony
actor Main
  new create(env: Env) =>
    let f: @{(U32): (U32 | None)} = @{(n: U32): U32 => n}
    match f(5)
    | let x: U32 => env.out.print(x.string())
    | None => env.out.print("none")
    end
```

This program compiled, then crashed. It is now a compile error. Each parameter type and the result type must now be equivalent to the matching type in the other signature: each is a subtype of the other. The rule also applies to a bare function used as a bare lambda type, for example with `P~f()`, and to a function pointer from `addressof` that you pass to a C function. The receiver of a method in `addressof` counts as its first parameter.

Signatures that worked before because both types are passed as pointers are also rejected. That includes types that differ only in capability, such as `C box` and `C ref`, or in the `^` of a result type, such as `String iso` and `String iso^`.

Before:

```pony
let f: @{(String box): Any val} = @{(s: String box): String => s.string()}
```

After:

```pony
let f: @{(String box): Any val} = @{(s: String box): Any val => s.string()}
```

A class no longer fits a trait or an interface if a method of the class takes or returns a bare lambda type with a different signature. It is a compile error to assign or pass the class as that interface, or to list the trait after `is`. A `match` or an `iftype` on it still compiles, but can take a different branch, and an `as` can raise an error.

In the `then` branch of an `iftype` with a trait, an interface or a union as its condition, a bare lambda that takes the condition's type no longer fits a bare lambda type that takes the type parameter. Write the same type in both: the type parameter, or the condition's type if the lambda's body needs it. For example, after `iftype A <: T then`, write `let g: @{(T): U32} = @{(x: T): U32 => x.v()}` instead of `let g: @{(A): U32} = @{(x: T): U32 => x.v()}`.

A bare function in a class can still have a different signature from the bare function it implements from a trait or an interface.

Some correct programs also failed to compile with an LLVM verification error. They had two bare lambdas where one signature has a machine word and the other has a pointer in the same place, even though neither was used as the other's type. They now compile.

## Fix unions in constraints and `iftype` conditions losing members

`ponyc` simplifies a union by removing a member that is a subtype of another member, so `(C ref | C box)` becomes `C box`. It also did that in the constraint of a type parameter and in an `iftype` condition or guard. Those compare capabilities exactly, and `C ref` doesn't fit `C box` there. So an `iftype` took the wrong branch:

```pony
class C

primitive P[A: (C ref | C box)]
  fun apply(): String =>
    iftype A <: (C ref | C box) then "yes" else "no" end

actor Main
  new create(env: Env) =>
    // Printed "no". Now prints "yes".
    env.out.print(P[C ref]())
```

`ponyc` now keeps each member that admits a type the others don't. The members don't need written capabilities: a `U8` now takes the `then` branch of `iftype A <: (Stringable | U8)`.

This also fixes a soundness bug. In a method with a guard such as `iftype A <: C ref or A <: C box`, `ponyc` treated `A` as `C box` alone, and a program could use that to modify a `val`.

Some programs no longer compile, because with a constraint of `(C ref | C box)`, `A` can now be `C ref`. You can't:

- return a `C box` as an `A`, or capture one as an `A` in a `match`
- pass `A` on as a type argument where the constraint is `C box`
- implement a method that has this constraint, or an `iftype` guard with this union, with one that has `C box` there

If you want `A` to be `C box` only, write that.

`ponyc` also checks an `A` against the union as a whole now, and rejects some code that is fine for each member:

- reading a field through an `A`
- passing `A` on where the constraint is `C #read`
- calling a method such as `values()` on `(Array[U8] ref | Array[U8] box)`, where neither result type is a subtype of the other
- passing an argument by a name that only one member's method uses
- calling a `fun box` method on an `A` that you read from a field in a `fun box`, `fun val` or `fun trn` method, with `(C trn | C box)`. The same is true for an `A` that a lambda or an object literal captures. Assign the `A` to a `C box` first, and use that
- using a `C ref` as a `B` in `[A: C ref, B: (A | C box)]`, or calling a `fun box` method on a `B` in `[A: C trn, B: (A | C box)]`. Write the type in place of `A`

The first three work with a capability set, which also admits `C val`. You can only use one in the constraint of a type parameter:

```pony
class C
  let n: U32 = 7

// Before
primitive Q[A: (C ref | C box)]
  fun f(x: A): U32 => x.n

// After
primitive Q[A: C #read]
  fun f(x: A): U32 => x.n
```

Test `C ref` before `(C ref | C box)`. A `C ref` now takes the first of two `iftype` branches that test them, without an error. As guards of a method, the second one is an error, because it can't be reached.

## Reject conflicting `iftype` specializations from two provided types

When a type lists two traits or interfaces that have the same method, their `iftype` specializations of it must now have the same guards, in the same order. Otherwise, the type must have its own unguarded method and at least one specialization. A specialization doesn't count if its guard always holds or never holds for the type arguments. Before, `ponyc` accepted some types where the specializations differ.

It accepted a type with one method of its own when both traits got their unguarded method from the same trait:

```pony
trait Base
  fun f(): U8 => 0

trait Left[A: Any val] is Base
  fun f(): U8 iftype A <: U8 => 1

trait Right[A: Any val] is Base
  fun f(): U8 iftype A <: (U8 | U16) => 2

primitive P[A: Any val] is (Left[A] & Right[A])
  fun f(): U8 => 3
```

`P`'s method ran for every type argument, and the specializations in `Left` and `Right` never ran.

It also accepted a type where one trait's specializations have no body, but only with the traits in one order:

```pony
trait Named[A: Any val]
  fun f(): U8
  fun f(): U8 iftype A <: U8

trait Bodies[A: Any val]
  fun f(): U8 => 0
  fun f(): U8 iftype A <: U8 => 1
  fun f(): U8 iftype A <: (U8 | U16) => 2

primitive P[A: Any val] is (Bodies[A] & Named[A])
```

`ponyc` now rejects both with "provided types have different iftype specializations of method 'f', local unguarded method and specialization required". To fix the error, give the type its own unguarded method and at least one specialization. They replace everything the type would inherit for that method, so write every specialization the type needs. Here `P[U8].f()` returns `1` and `P[U16].f()` returns `2`. To keep the old result, give each specialization the same body as the unguarded method:

```pony
primitive P[A: Any val] is (Left[A] & Right[A])
  fun f(): U8 => 3
  fun f(): U8 iftype A <: U8 => 1
  fun f(): U8 iftype A <: (U8 | U16) => 2
```

The same goes for a trait or interface that only declares the method, without a body or specializations, if it's next to one that has specializations.

## Fix `iftype` method specializations when another type parameter's constraint mentions the guarded one

`ponyc` rejected a method with an `iftype` specialization when the constraint of one of its type parameters mentioned the type parameter in the guard, with "specialization type parameter constraint does not match the default". This program now compiles and prints `1`:

```pony
trait T
  fun f[X: Any val, Y: X](): U8 => 0
  fun f[X: Any val, Y: X](): U8 iftype X <: U8 => 1

class C is T

actor Main
  new create(env: Env) =>
    env.out.print(C.f[U8, U8]().string())
```

## Fix pony-doc dropping parentheses in nested viewpoint types

`pony-doc` could document the wrong type for a method that a type inherits when the left side of a viewpoint was itself a viewpoint. For example, `Holder` inherits `view` here:

```pony
trait Viewer[V: Any #any, T: Any #read]
  fun view(x: V^->T) => None

class Holder[A: Any #read, B: Any iso, C: Any #read] is Viewer[A->B, C]
```

The documentation for `Holder.view` showed the type of `x` as `A->B^->C`, which means `A->(B^->C)`. It now shows `(A->B^)->C`.

## Fix C code calling the wrong method of a `\c_api\` type

C code calls a method of a `\c_api\` type by the name of the type, an underscore and the name of the method. If that was also a name that `ponyc` used internally for another method of the type, C called the other method:

```pony
primitive \c_api\ Math
  fun val add(x: I64, y: I64): I64 => x + y
  fun val val_add_www(x: I64, y: I64): I64 => x * y
```

Here `Math_val_add_www(6, 7)` in C called `add` instead of `val_add_www`, and with the wrong arguments, so the result was a garbage number. There was no error or warning. C now calls `val_add_www`.

The internal names of the methods of `\c_api\` types look different because of this. There's now a `$` after the name of the type, so `Math_val_add_www` is `Math$val_add_www`. You can see these names in a debugger, for example.

## Fix rejection of valid generic calls that need a concrete type argument

When a type parameter's constraint has a constructor, its type argument has to be a concrete type. `ponyc` didn't take that into account when it inferred a type argument for a call to a generic method or to a generic type's constructor. It could choose a type that isn't concrete and then reject the call:

```pony
primitive P
  fun take_read[A: String #read](s: A): USize => s.size()

actor Main
  new create(env: Env) =>
    let r: String ref = String
    let u: (String ref | String val) = r
    P.take_read(u)
```

```
a constructable constraint can only be fulfilled by a concrete type argument
```

`String box` is concrete and accepts both a `String ref` and a `String val`, so `ponyc` now infers `String box`.

A call could also fail when the type parameter had a default type argument that the argument fits, and the argument was a consumed value whose type isn't concrete, such as a type parameter that can be `iso` or `trn`:

```pony
primitive P
  fun take[A: String #any = String val](s: A) => None

  fun forward[T: (String iso | String trn)](t: T) =>
    take(consume t)
```

`ponyc` inferred `T` for `A` instead of using the default. `T` isn't concrete, so the call was an error. `ponyc` now uses the default, `String val`.

## Fix pony-lsp signature help missing on reordered named arguments

When you passed `where` arguments in a different order than the method declares them, pony-lsp showed no signature help for some of them. For example, there was no signature help with the cursor on `2`:

```pony
primitive Adder
  fun add(a: U32, b: U32): U32 => a + b

actor Main
  new create(env: Env) =>
    let sum = Adder.add(where b = 2, a = 1)
```

Signature help was also missing on the left side of a first argument that uses `is`, `isnt`, `as` or `=`, such as `x` in `f(x is None, 1)`, and could be missing on a `where` argument when you left out an earlier argument that has a default value.

pony-lsp now shows the signature in all of these places and highlights the right parameter.

## Speed up parsing

`ponyc` spends less time parsing. In our measurements, parsing an empty program and the `builtin` package takes about 45% less CPU time. Parsing is a small part of a compile, so you won't see much of a difference overall. Compiling an empty program up to and including type checking takes about 4% less CPU time.

## Fix `\likely\` and `\unlikely\` on match cases

The `\likely\` and `\unlikely\` annotations on a match case only had an effect when the case's pattern was a single capture or value without parentheses. They did nothing for a tuple pattern or a pattern in parentheses, and they never applied to the check of the case's guard.

```pony
actor Main
  new create(env: Env) =>
    describe(env, (U32(1), "a"))

  fun describe(env: Env, x: ((U32, String) | (U32, Bool) | None)) =>
    match x
    | \likely\ (let n: U32, let s: String) => env.out.print(s)
    | \unlikely\ (let n: U32, let b: Bool) if b => env.out.print("true")
    else
      env.out.print("other")
    end
```

The compiler ignored both annotations in this program. It now applies them to each check of the pattern and to the result of the guard.

## Fix `is` and `isnt` on a tuple with a type alias

`is` could give the wrong answer when it compared two tuples and only one of them had a type alias for its type. `isnt` was wrong in the same way.

```pony
type Point is (U64, U64)

actor Main
  new create(env: Env) =>
    let a: Point = (1, 2)
    let b: (U64, U64) = (1, 2)
    env.out.print((a is b).string())
```

This printed `false`. It now prints `true`. The result could also be wrong when the alias was the type of an element in a larger tuple.

If the two tuples had different sizes, the compiler could crash instead. For example, it crashed when it compared a `Point` with a `(U64, U64, U64, U64)`, or two aliases for tuples of different sizes. These programs now compile, and `is` gives `false`.

## Fix wrong values passed to C for numbers in unions and interfaces

An FFI call could pass the wrong value when the argument was a union of one number type and the parameter was that number. This should print `5`. On 64-bit platforms, it printed a different large number each time, because C got an address:

```pony
use @llabs[I64](x: I64 box)

actor Main
  new create(env: Env) =>
    let x: (I64 ref | I64 val) = I64(-5)
    env.out.print(@llabs(x).string())
```

It could also pass the wrong value when the argument was a number and the parameter was a union, an interface or a trait, such as `(I64 | None)` or `Any val`. For an integer as large as a pointer, C got the integer itself. If C passed it back to Pony or used it as a pointer, the program could crash. With most other number types, both kinds of call didn't compile, or crashed the compiler.

These calls now compile, and C gets the same value as when you assign the argument to a variable of the parameter's type first and pass that. If your C function takes the number itself, a call that worked before now gives it a different value, and the compiler doesn't report that. Declare the parameter with the number's type:

```pony
// Before
use @set_id[None](id: Any val)

// After
use @set_id[None](id: U64)
```

If it takes an address and you have a `USize`, declare the parameter as `Pointer[None]`.

An argument after `...` has no declared type, so C still doesn't get the number if the argument is a union. To pass the number in `x` above, assign it to an `I64 box` variable first.

The compiler also crashed on some FFI calls that aren't valid, such as `@f[F64]()` when another call of the same function returns an `I64`. It now reports an error.

## Fix swapped type labels in `as` errors

When an `as` isn't possible because of capabilities or because a struct has no type descriptor, the error lists a "match type" and a "pattern type". The two were the wrong way round, and the opposite of what the same labels mean in the errors for `match`.

```pony
class A

primitive P
  fun f(x: (A ref | None)): A val ? =>
    x as A val
```

For this program, the compiler reported `A val` as the match type and `(A ref | None val)` as the pattern type. The match type is now the type of the expression, `(A ref | None val)`, and the pattern type is the type after `as`, `A val`.

## Fix wrong and missing hints when a receiver can't call a method

When a call failed because of the receiver's capability, the compiler could add the hint "you are trying to change state in a box function; this would be possible in a ref function" to the error even if a `ref` function wouldn't help. For example, in this program the receiver's capability doesn't depend on the function:

```pony
class Counter
  fun ref increment() => None

class Reader[A: Any #read]
  fun box f(c: A->Counter ref) => c.increment()
```

Another hint says that the call would be possible if the arguments and return value were all sendable. The compiler never added that hint to a "receiver type is not a subtype of target type" error, even for a program like this one, where sendable arguments make the call possible:

```pony
class Names
  var _names: Array[String] ref = Array[String]

  fun ref set(names: Array[String] ref) => _names = names

actor Main
  new create(env: Env) =>
    let names: Names iso = recover Names end
    names.set(Array[String])
```

The compiler now checks the call again with the change before it gives either hint. When a call to a `ref` method in a `box` function needs both changes, a single hint says so.

## Fix crash or wrong result when calling a bare function through a trait

A class can override a trait's bare function with one that accepts a wider parameter type. When the trait's parameter was a number, a `Bool` or a tuple and the override's was a type such as `Any val` or `(U8 | None)`, calling the function through the trait, or passing it to C with `addressof`, could make the compiler crash or fail with a "Module verification failed" error:

```pony
trait T
  fun @f(x: U8): U64

class C is T
  fun @f(x: Any val): U64 =>
    match x
    | let u: U8 => u.u64() + 100
    else 0
    end

actor Main
  new create(env: Env) =>
    let t: T val = C
    env.out.print(t.f(42).string())
```

The same could happen when a function had two or more parameters and the override returned a narrower type, such as `U64` where the trait returns `Any val`.

An override can also return `None` where the trait's bare function returns a wider type, such as `(U64 | None)` or `Any val`. Such a program compiled, but the caller could get a garbage value instead of `None`. This one printed `0`:

```pony
trait T
  fun @f(): (U64 | None)

class C is T
  fun @f(): None => None

actor Main
  new create(env: Env) =>
    let t: T val = C
    match t.f()
    | None => env.out.print("none")
    | let u: U64 => env.out.print(u.string())
    end
```

Both programs now give the right result: the first prints `142` and the second prints `none`. Calls through interfaces, unions and intersections, and functions passed to C with `addressof`, are fixed too.

## Fix wrong advice to use `fun ref` when a field can't be written

When you assigned to a field in a `box`, `val` or `tag` function, the compiler told you to use `fun ref`, even if a `ref` function couldn't write to the field either. This program got that advice, but `_config` is a `val`, so nothing can write to its fields:

```pony
class Config
  var retries: U8 = 3

class Client
  var _config: Config val = recover val Config end

  fun box disable_retries() => _config.retries = 0
```

The error is now "left side is immutable", the same as in a `ref` function. If a `ref` function could write to the field but the value isn't safe to write there, the error is only "cannot write to a field in a box function". If a `ref` function could make the write but the method is `_final`, the error says that a `_final` method must be `box`.

## Fix compiler crash on recover blocks with don't-care expressions

The compiler previously aborted with an assertion failure when compiling a `recover` block in statement position whose body ended with an untyped don't-care (`_`), a tuple assignment containing one, or a conditional branch ending with one (such as `recover _ = U32(1) end` or `recover (_, let a) = (U32(1), U32(2)) end`).

These `recover` blocks now compile. For a tuple assignment containing `_`, the compiler checks capability recovery for the other elements and reports an error when recovery is not valid.

## Fix consumed-field check falsely rejecting same-named types from other packages

A Pony program can consume a `var` field and reassign it in the same expression. Previously, if a type `Box` consumed a field `c` and another package defined a different `Box` with a `var c` field, accessing `c` on an `other.Box` instance in the reassignment expression or in a called function failed with `Cannot reference consumed field or a field of the same type after consume or in any function called.`. Similarly, if `Box` consumed a nested field `inner.c`, consuming `inner` on an `other.Box` instance in a called function failed with `Cannot consume parent object of a consumed field in function call tree.`.

The compiler now compiles both cases when the types come from different packages. After the `consume`, the compiler still rejects accessing a `var` field of the same name on the consumed field's owner type and consuming a parent field on the enclosing type.

## Fix miscompilation when destructuring a union of tuples or matching a tuple

In optimized builds, `ponyc` could miscompile code that destructured a union of tuples into newly declared or previously consumed local variables, causing wrong values or crashes at runtime. The same miscompilation could happen when a left-hand-side receiver expression in that destructuring consumed a local variable, or when matching a tuple pattern against a union, intersection, or interface value (such as `Any`) and capturing elements into local variables.

`ponyc` now compiles these union-of-tuples destructuring assignments and tuple pattern matches accurately under optimization.

## Fix extra errors after a bad argument to a call that infers type arguments

Since 0.70.0, some calls that infer type arguments got a second error after a bad argument. This problem affected calls to a generic method or constructor, such as `M.m(...)`, `M~m(...)`, `obj.m(...)`, `M.>m(...)`, or `Bar(...)` where `Bar` has `new create[B: Any val](b: B)`. It also affected a constructor call on a type whose type parameters all have default type arguments, such as `Foo(...)` where `Foo` is `class Foo[A: Any val = U8]`.

When a call had too many arguments, ponyc reported the "too many arguments" error two times. For example, ponyc reported the error two times for this program:

```pony
primitive M
  fun m[B: Any val](b: B) => None

actor Main
  new create(env: Env) =>
    M.m(U8(1), U8(1))
```

Now ponyc reports the error one time:

```
Error:
main.pony:6:9: too many arguments
    M.m(U8(1), U8(1))
        ^
    Info:
    main.pony:2:21: definition is here
      fun m[B: Any val](b: B) => None
                        ^
```

After some other bad arguments, ponyc checked the arguments a second time. These bad arguments are a named argument that matches no parameter, a named argument for a parameter that already has an argument, and update sugar on an `update` method that has no `value` parameter. The second check could report a second error. When the bad argument left a parameter with no argument, the second error was "not enough arguments" or "could not infer the type arguments of 'm'". For example, `M.m2(U8(1) where c = U8(2), c = U8(3))` caused a second error for `fun m2[B: Any val](a: B, b: B, c: B)`, because `b` has no argument. The second check could also report an error from the check of the arguments against the parameters, such as "argument not assignable to parameter". For example, `M.m3(U8(1), "x", U8(2) where d = U8(1))` caused a second error for `fun m3[B: Any val](a: B, b: U8, c: B)`.

Now ponyc reports one error for the argument list, as it does for a call to a method with no type parameters. ponyc still reports errors inside other arguments at the same time. Errors from the check of the arguments against the parameters, such as "argument not assignable to parameter", show after you fix the first error.

## Fix a child process getting no stdin when your program had closed its own stdin

A child process that you started with `StartProcess` got no stdin if your program had closed its own stdin, file descriptor 0, before it started the child. A read from stdin in the child failed with "Bad file descriptor", and the data that you wrote to the child through its `ProcessMonitor` didn't arrive.

Now the child gets its stdin pipe even when your program has closed its own stdin.

## Fix `iftype` mishandling package-qualified types named like a type parameter

When a type parameter's constraint was a type from another package with the parameter's name, such as `A: p.A`, an `iftype` or an `iftype` specialization guard on that parameter lost the constraint. Inside the `then` branch or the guarded method, the parameter was constrained only by the type on the right of `<:`, so calling a method of `p.A` failed with an error such as `couldn't find 'foo' in 'Stringable'`. ponyc now keeps the constraint:

```pony
use p = "pkg"

class G[A: p.A #read]
  fun f(a: A): U8 =>
    iftype A <: Stringable #read then a.foo() + 1 else a.foo() end
```

The subtype in an `iftype`, or in an `iftype` specialization guard, must be a type parameter or a tuple of type parameters. When the subtype was a package-qualified type, such as `iftype p.A <: Stringable #read`, and a type parameter with the same name was in scope, ponyc treated the type as that parameter: it narrowed the parameter, and the program compiled. ponyc now rejects a package-qualified subtype with an error that the subtype must be a type parameter or a tuple of type parameters. To narrow the type parameter, write its own name:

```pony
// Before
iftype p.A <: Stringable #read then a.string() else "" end

// After
iftype A <: Stringable #read then a.string() else "" end
```

## Fix lambda captures of `this` and fields in `box` methods

In a `box` method, a lambda capture without a written type failed when its value's type was a viewpoint of `this`, as a field's type or `this`'s own type is. Capturing a field, as in `{()(x = _f): U32 => 1}`, capturing `this` itself, or capturing a tuple that held either one was rejected with errors such as `Foo box is not a subtype of Foo ref^`. Partial application through `this`, such as `this~g()`, failed the same way. All of these now compile. The captured value has the type the enclosing method sees: a `box` method's field `let _f: Foo` is captured as a `this->Foo ref`, where `this` is the receiver of that method.

The same holds for a local or parameter whose type views through `this`, captured by name or used in an object literal:

```pony
class C
  fun g(): U8 => 7
  fun f(): U8 =>
    let me = this
    let h = {()(me): U8 => me.g()}
    h()
```

`me` has the type `this->C ref` in the lambda too.

## Fix parallel work staying on one scheduler thread

In a program with one always-busy actor and a second actor that ran only now and then, such as one a timer sends to, the runtime could run a later burst of parallel work on a single scheduler thread for seconds, or until the work ran out. The same happened in a program that keeps a timer or a listening socket registered and runs with `--ponynoblock`, when the busy work wasn't on the first scheduler thread: no other thread could ask that first thread to help.

That work now spreads to the suspended scheduler threads. While a busy actor shares its thread with short-lived work, a suspended thread can now wake, find no work, and suspend again. Each busy scheduler thread causes this at most about once per 64 `--ponysuspendthreshold` periods, which is about 32 to 128 ms at the default on most platforms, plus once after the thread it woke last finds work.

## Show the method name of a lambda type in errors

When an error showed the type of a lambda whose method isn't called `apply`, it left out the method's name. Two types that differ only by that name looked the same.

```pony
actor Main
  new create(env: Env) =>
    let f = @{foo(x: U32): U32 => x}
    let g: @{bar(U32): U32} = f
```

The error for this program said that `@{(U32): U32} val` isn't a subtype of `@{(U32): U32} val^`. It now says that `@{foo(U32): U32} val` isn't a subtype of `@{bar(U32): U32} val^`. A type whose method is `apply` is still shown without the name.

The documentation that `pony-doc` generates and the hover text from `pony-lsp` now show the name too.

## Fix pony-lsp finding nothing in projects opened through a symlink

When you opened a project through a path with a symlink in it, hover, go to definition, find references, document symbols and the rest of pony-lsp's features found nothing. Errors were reported for the file's real path, so your editor didn't show them in the file you had open. One symlink anywhere in the path was enough. On macOS, `/tmp` is a symlink.

These features now work in such a project, and results and errors use the path you opened. If you have the same file open through both paths, errors show up in both.

In any project, if you closed a file that had errors and then fixed them, your editor could keep showing them. They now go away the next time that package is compiled by itself, or when a program that uses it compiles without errors.

## Fix wrong results of `is` and `isnt` for numbers and tuples

The result of `is` and `isnt` could depend on how a value was stored or typed. These cases were wrong:

* Floats. `0.0 is -0.0` was `true`, and a `NaN` wasn't the same as itself. Two floats are now the same if they have the same type and the same bits, which matches `digestof`. Two floats that were both in a union or an `Any` already worked like that.
* A tuple with an element whose type is a union, a trait or an interface, compared with a tuple in a union or an `Any`. If the element was a number or a tuple, the result could be `false` for tuples with the same values.
* `U128` and `I128` in a union or an `Any`. Two values that differ only in their high 64 bits were the same, and two equal values could be different. On 32-bit Arm, `U64`, `I64` and `F64` had the same problem with their high 32 bits.
* On 64-bit platforms, a number of at most 32 bits that a `match` took, as a union or an `Any`, out of a tuple in a union or an `Any`. It wasn't the same as an equal number in another union or `Any`.
* A number in a union of numbers and tuples, compared with a value in another union, when the unions share no number type but both have a tuple. The result could be `true` for a number and a string.

This program is an example of the second case. It printed `false`, and now it prints `true`:

```pony
actor Main
  new create(env: Env) =>
    let a: (Any val, U8) = (U64(7), 1)
    let b: Any val = (U64(7), U8(1))
    env.out.print((a is b).string())
```

Some library code compares with `is`, so it also gives different results for floats:

* `SetIs` and `MapIs` can now find a `NaN` that you put in, and `dedup` and `unique` of `Iter` now remove repeated `NaN`s.
* `find`, `contains` and `rfind` of `Array`, and `find` and `contains` of the persistent `Vec`, now find a `NaN` with the same bits. They no longer find `0.0` when you look for `-0.0`.
* `assert_is` and `assert_isnt` of PonyTest now treat `0.0` and `-0.0` as different, and a `NaN` as the same as itself.

If you want a search to use `==` for floats, pass a function. Before:

```pony
array.contains(x)
```

After:

```pony
array.contains(x, {(l, r) => l == r })
```

## Fix pony-lsp compiling the directory of files that aren't Pony source

pony-lsp treated every file you opened or saved as Pony source and compiled the directory it's in. If you opened `corral.json` or `README.md` in a directory without Pony files, you got the error message "no Pony source files in module" each time. For documents that aren't files on your machine, such as a new document you haven't saved yet or the old side of a diff, it reported errors for paths that don't exist.

It now ignores everything except local files with a name that ends in `.pony` and doesn't start with a dot.

pony-lsp also failed to start if your editor sent the project's location as `file:/path` or `file://localhost/path`, or if a workspace folder was a remote one, such as `vscode-vfs://github/owner/repo`. The first two now work, and remote folders are left out.

## Fix wrong types in the C header for `\c_api\` types

The C header that `ponyc` writes for a `\c_api\` type could declare a method with types that differ from the method's own types. In this example, the header declared `void* Numbers_add_one(void* x)`, but the function takes and returns a `double`:

```pony
type Real8 is F64

primitive \c_api\ Numbers
  fun add_one(x: Real8): Real8 => x + 1
```

This happened when the type of a parameter or a result was an alias for a number type, a viewpoint of a type parameter such as `this->A`, or a union that is a number for the given type arguments, such as `(A | U64)` when `A` is `U64`. It also happened when a method had `iftype` specializations and a condition used a type parameter or `this` inside another type, as in `iftype A <: Array[B] val`. The header could then have the types of a different specialization from the one that `ponyc` exports. The header now has the types of the exported method.

If a parameter was a `None`, the header wasn't valid C. The parameter is now a `void*`. If a method used a `USize`, the header needed `size_t` but didn't include `<stddef.h>`. Now it does.

As documented, a method with a tuple in its signature isn't exported. That now includes a tuple behind an alias or a viewpoint. If a `\c_api\` class, struct or actor has only methods like that, you now get the error that it has no exportable methods.

`ponyc` crashed if a `\c_api\` type alias was for a number type or `Bool`. It now reports an error.

`ponyc` ignored `\c_api\` on a type alias for another type alias. The header had none of the type's methods, and there was no error. `Boxed` is now exported like any other alias for a class:

```pony
class Box[A: Any val]
  let _value: A
  new val create(value: A) => _value = value
  fun get(): A => _value

type BoxOf[A: Any val] is Box[A]

type \c_api\ Boxed is BoxOf[U64]
```

If the other alias is for a type that can't be exported, such as a union, a tuple or a trait, you now get an error.

## Fix spurious viewpoint errors from captures, partial applications, and default type arguments

Some programs were rejected with `only 'this', refcaps, and type parameters can be viewpoints` even though they wrote no such viewpoint. The error pointed at a type that was correct. It happened when:

- A lambda, an object literal, or a partial application captured a value read from an object with a type parameter as its type argument, such as an element of a `ReadSeq[T]`.
- A partial application used a method with `this->` in a parameter or result type, on a receiver such as `Cell[A] box` where `A` is a type parameter.
- A type parameter had a default such as `B = T->A`, and `T` was a class type or a type alias of one. `T` could come from a type argument, as in `C[A, Foo box]`, or from its own default.

For example, this was rejected:

```pony
interface Getter[T]
  fun apply(): box->T

primitive First
  fun apply[T](xs: ReadSeq[T]): Getter[T] ? =>
    let x = xs(0)?
    object
      fun apply(): box->T => x
    end
```

```
Error:
main.pony:5:20: only 'this', refcaps, and type parameters can be viewpoints
  fun apply[T](xs: ReadSeq[T]): Getter[T] ? =>
                   ^
Error:
main.pony:5:20: only 'this', refcaps, and type parameters can be viewpoints
  fun apply[T](xs: ReadSeq[T]): Getter[T] ? =>
                   ^
```

For this program, the workaround was to write the local's type, as in `let x: box->T = xs(0)?`. The program now compiles without it. A captured value read from a `val` object, such as an element of a `ReadSeq[T] val`, can still need its type written.

## Fix compile errors when a directory is named `builtin`

If the directory of a package had a directory named `builtin` in it, ponyc used that directory in place of the `builtin` package of the standard library. The program failed to compile with errors such as `can't find definition of 'None'`. The same thing happened when you ran ponyc in a directory that had a `builtin` directory in it, or when `pony_modules` had a package named `builtin`, even if the program didn't use that package.

`use "builtin"`, and the types that every Pony file has without a `use`, no longer come from a `builtin` directory in your package, in the current directory, or in `pony_modules`. They come from the standard library. To use your own package in a directory named `builtin`, give a relative path:

```pony
use b = "./builtin"

actor Main
  new create(env: Env) =>
    env.out.print(b.Helper())
```

If your package has a directory named `builtin`, and you write `use b = "builtin"` and then use a name that only that directory has, the error says to use `"./builtin"`.

## Fix wrong values passed to C for small integers

A C function could get a wrong number for an argument of type `Bool`, `U8`, `I8`, `U16` or `I16`. In this example, `n.u16()` is 65535, but C could get 131071:

```pony
use @send_port[None](port: U16)

actor Main
  new create(env: Env) =>
    let n = env.args.size().u32() + 0x1FFFE
    @send_port(n.u16())
```

It depended on the platform, the C compiler and how the C code was optimized. On x86-64 Linux, it happened with optimized C code that Clang compiled. That includes the C files in a package that `ponyc` compiles for you, unless you use `--debug`. A call through a C function pointer had the same problem.

An argument after `...`, as in a call to `printf`, could be wrong with any C compiler, also with `--debug`. For example, C could get 255 for an `I8` of -1.

In the other direction, C could get a wrong number from a Pony function that returns one of these types, on RISC-V, 32-bit Arm and macOS on Arm. This was for the methods of `\c_api\` types, bare functions, bare lambdas, and methods that you pass with `addressof`. A `Bool` result could also be wrong on x86, with any C compiler. On 64-bit RISC-V, it also happened with `I32` and `U32`, for these results and for the arguments of a call through a C function pointer.

## Fix `--sysroot` builds linking against the build machine's libraries

When you built a program for your own platform with `--sysroot`, ponyc still used some of the build machine's directories. The program could be linked against libraries that aren't in the sysroot:

* ponyc took the newest GCC on the machine, even if the sysroot had its own. It now takes the GCC in the sysroot. If the sysroot has none for the target, ponyc looks outside it, as before. This also applies when you build for another platform.
* ponyc searched the build machine's `/usr/local/lib` and `/opt/local/lib` for libraries, and `/usr/local/cxx_atomics` on DragonFly. It now searches only the `/usr/local/lib` in the sysroot.
* In a Nix environment, ponyc used the libraries, C headers and dynamic linker from the environment. It now ignores the Nix environment in these builds.

If you need a library from outside the sysroot, name its directory with `--lib-path`.

When you build for macOS, `--sysroot` names an SDK, and nothing changes.

## Check constant shift counts the same way on every platform

ponyc rejects a shift by an integer literal that isn't less than the number of bits in the type. It did that only for the platform that you compiled for. This compiled on a 64-bit platform and failed on a 32-bit one:

```pony
let a: USize = USize(1) << 40
```

It's now an error on every platform, because `USize` and `ISize` can have 32 bits. `ULong` and `ILong` have 32 bits on 64-bit Windows too. If you need 64 bits everywhere, use `U64` or `I64`. For example, code that puts a number together from bytes can do that in `U64` and convert it at the end.

Before:

```pony
fun length(a: U8, b: U8): USize =>
  (a.usize() << 32) or (b.usize() << 24)
```

After:

```pony
fun length(a: U8, b: U8): USize =>
  ((a.u64() << 32) or (b.u64() << 24)).usize()
```

If the code is only for platforms where the type has 64 bits, put it in an `ifdef` that says so: `ifdef not ilp32` for `USize` and `ISize`, or `ifdef lp64` for any of the four types. Only the flags `ilp32`, `llp64` and `lp64` count for this. A shift in `ifdef windows` or `ifdef native128` is still an error.

ponyc now also checks shifts of types with a fixed width, such as `U32(1) << 40`, in code that it didn't check before: code for other platforms in an `ifdef`, code that the program doesn't use, and calls with `.>`.

## Fix generic calls on intersections failing because of code that never runs

In a generic call on an intersection, such as `(T1 & T2)`, only one of the types needs a method that accepts the type argument. When another of the types had a method that doesn't accept it, `ponyc` could crash, or reject the program because of code that never runs with that type argument. This happened when that other method had a default body, or when the program used a class that implements only that other type.

```pony
interface val Named
  fun name(): String

trait val TakesNamed
  fun describe[A: Named](a: A): String

trait val TakesAny
  fun describe[A: Any val](a: A): String

class val OnlyNamed is TakesNamed
  fun describe[A: Named](a: A): String => a.name()

class val Both is (TakesNamed & TakesAny)
  fun describe[A: Any val](a: A): String => "both"

actor Main
  new create(env: Env) =>
    let only: TakesNamed = OnlyNamed
    let both: (TakesAny & TakesNamed) = Both
    env.out.print(both.describe[U8](1))
```

`ponyc` rejected this program with "can't find a compatible 'name' method on type 'U8 ref'". It now compiles and prints `both`.

Some calls like this one can still fail. The cases we know of are:

- The type arguments of the call, or of the type that the method comes from, have a recursive type alias with an `iso` or a `trn` inside it.
- The type arguments of the call and of the type that the method comes from have more than four `iso` or `trn` types in total.
- Only the capability of the type argument is wrong, and it isn't a `tag`, such as `A!` where `A` is an `Array[U8] iso`.

## Fix pony-lsp losing files and errors when it compiles more than once

If you opened a file while pony-lsp was compiling something else, it could be left without any results until you saved it. With files from two packages open when your editor started, that was the case for one of them. If you saved a fix while a compile was failing, the fix wasn't noticed and the old error stayed. pony-lsp now compiles those files after the running compile, in the order you opened or saved them.

If your editor requested the outline of a file before pony-lsp had a result for it, the outline was empty, and stayed that way in editors that only ask once, such as Zed and Visual Studio Code. pony-lsp now waits for the compile and then answers.

Compiling one project also removed the errors of every other project from your editor, even if they were still there. Errors now stay until the project is compiled again, or the package they're in compiles without errors. After you save a file and its package is compiled, programs that failed to compile before are compiled again, because they could be using that package.

If you use the `pony_compiler` library, `SourceFile.len` and `SourceFile.hash()` no longer include a null byte at the end of the file.

## Fix crashes and wrong values from tuples and numbers in methods called through a trait or interface

Calling a method through a trait or interface could crash or give a wrong value if the method returned a tuple, a number or a `Bool` and the trait or interface declared a wider type, such as `Any val`. A tuple was affected if one of its elements, or a field of an element, had a method that returned the same tuple. A number or a `Bool` was affected in its own methods, as in this program. It segfaulted, and now prints `72057594037927936`:

```pony
interface val HasBswap
  fun bswap(): Any val

actor Main
  new create(env: Env) =>
    let none: HasBswap = Nothing
    none.bswap()
    let n: HasBswap = One()
    match n.bswap()
    | let s: Stringable => env.out.print(s.string())
    end

primitive Nothing
  fun bswap(): Any val => None

primitive One
  fun apply(): HasBswap => U64(1)
```

Whether such a program was affected also depended on the order of its code. Moving a statement could make the problem appear or go away.

The order of the code could also make a function or behavior crash or read wrong values from a tuple parameter, if the trait or interface declared that parameter as a union of tuples. The order no longer changes what the function or behavior reads.

## Fix the `\noalloc\` check missing methods and rejecting valid ones

A release build checks at link time that `\noalloc\` methods don't allocate. The result could depend on how your `ponyc` was built, and on `--static`.

The check could miss a method that the compiler inlined everywhere, such as a method of a primitive or a struct, or a behaviour. If the method allocated, the program linked anyway. This happened with `--static`, and with a `ponyc` that was built without runtime bitcode, such as one built with gcc or MSVC. This program now gets an error in every release build:

```pony
class Foo
  let n: U64
  new create(n': U64) => n = n'

primitive Maker
  fun \noalloc\ make(n: U64): Foo => Foo(n)

actor Main
  new create(env: Env) =>
    env.out.print(Maker.make(env.args.size().u64()).n.string())
```

The check also rejected methods that don't allocate. You can now use these in a `\noalloc\` method in every release build:

- `is` and `digestof` on values that can be boxed numbers or tuples, such as an `Any val`
- `==` and `hash` on a `String`
- the math methods of `F32` and `F64`, such as `tan`
- with `--thin-lto`, a call to a `\noalloc\` method in another package

A `\noalloc\` method still can't contain an FFI call. If it calls a method that makes one, that's an error too, unless the compiler knows that the C function doesn't allocate. It knows this for functions such as `memcmp`, but not for your own C functions. If you build your C library for LTO, the compiler could see such a function and accept it before. That's an error now, as it already was for a library that isn't built for LTO.

If a method sent a message, created an actor, made an array bigger, or allocated an object with a `_final`, the error could say that it performs an FFI call. It now says that the method sends a message, creates an actor or allocates.

## Fix compiler crashes when using a tuple as an interface

`ponyc` stopped with an internal failure when you read a tuple from a field and used it as an interface, if the receiver wasn't `ref`:

```pony
class Pair
  let _pair: (Array[U8] ref, U8) = ([1], 2)

  fun apply(): Any box =>
    _pair
```

It crashed, or stopped with the same internal failure, when you consumed a tuple to a different capability and used it as an interface:

```pony
actor Main
  new create(env: Env) =>
    let x: (I64, U8) = (5, 5)
    let y: Any box = consume box x
```

Two other uses of a tuple as an interface failed the same way: the old value of a tuple field that you assign to through an `iso` or `trn` receiver, and, inside a `recover` expression, a tuple parameter that isn't sendable. All of these now compile.

## Fix pony-lsp not starting with a missing workspace folder or with projects that link to each other

If one of your workspace folders didn't exist, pony-lsp refused to start for all of them. It now leaves that folder out, writes a warning to its log, and starts with the rest.

If projects had each other as dependencies through symlinks, pony-lsp could take forever to start, because it followed the links in circles. It no longer does that. On Windows, where pony-lsp doesn't resolve symlinks, it still does.

If two dependencies of your project used the same third one, only one of them got the dependencies of that third one. If you opened a file of the other, you could get an error that a package can't be loaded. The same happened if two dependencies used each other. pony-lsp now finds the packages in both cases.

## Fix compiler errors and crashes for `\by_value\` FFI calls

If a parameter or the result of a C function was a `\by_value\` struct, you could only call the function from the program's own package. A call in any other package failed to compile with an error such as "FFI thunk '__pony_thunk_point_sum' not found". Now it works in every package:

```pony
use @point_sum[F64](p: Point \by_value\)

struct Point
  var x: F64 = 0
  var y: F64 = 0

primitive PointSum
  fun apply(p: Point): F64 => @point_sum(p)
```

The compiler also ignored the `if` condition of a `\by_value\` declaration. If you had one for each platform, a call could use the declaration for another platform, or the compiler could crash:

```pony
use @window_move[None](p: Point \by_value\, flags: U32) if windows
use @window_move[None](p: Point \by_value\) if not windows

primitive MoveWindow
  fun apply(p: Point) =>
    ifdef windows then
      @window_move(p, 0)
    else
      @window_move(p)
    end
```

The compiler now uses the declaration whose condition is true for the build.

If two packages call the same C function with a `\by_value\` struct, their declarations now need the same number of parameters, types of the same sizes, and `\by_value\` in the same places. Otherwise, you get an error. Some programs with `\by_value\` in only one of the two declarations compiled before, although only one of the calls could be right. The compiler doesn't compare the structs.

## Fix linking a runtime for the wrong word size on Linux

When `ponyc` links a static Pony runtime on Linux, it skips directories with startup objects (`crtbeginS.o` or `crtbeginT.o`) for another architecture. It didn't look at whether the objects are 32-bit or 64-bit. So for a `riscv64` target, it could take a directory for `riscv32`, and for an x86-64 target, it could take one for the x32 ABI.

The link then failed with an error from the linker about incompatible files, even if a directory with the right runtime came later. `ponyc` now skips the wrong directory and uses the right one. If there is none, you get an error that names the directories it skipped. It checks the C library's startup objects in the sysroot the same way.

## Fix a listener accepting after it closes itself in `_on_accept`

If you closed a `TCPListener` in its `_on_accept`, the listener still tried to accept another connection. On Windows, it could get a connection that was already waiting. On other platforms, its socket was closed by then, and the operating system could have given the socket's descriptor to another socket. If that was a listening socket that blocks, the program could hang. If a connection was waiting on that socket, your listener could get it. If you use your own backend and its `accept` still returned connections, the listener kept accepting them until it reached its limit.

The listener now stops accepting when you close it.

`pony_os_accept`, the runtime function behind this, now returns -1 for an event that the actor has unsubscribed. If you call it directly, you could get a connection for such an event before, as long as its socket was open. Accept the last connections before you unsubscribe the event.

## Fix compiler crash on a viewpoint through a type parameter with an invalid constraint

`ponyc` could crash when a type parameter that no type can satisfy was on the left side of `->`. Nothing is both a `String val` and a `String ref`, so nothing can be a `T` inside this `iftype`:

```pony
trait T1
class C is T1

primitive P
  fun f[T: String val](x: T) =>
    iftype T <: String ref then
      let g: T->T1 ref = C
    end
```

`ponyc` now reports an error instead. It's the same error that you get for this `iftype` with any other code in the branch:

```
type parameter constraint has no valid capability
```

The same crash happened with `iftype T <: (U8, U8)`, and when the constraint was a type alias for a tuple or for a viewpoint, as in `[T: Pair]` with `type Pair is (U8, U8)`. You now get an error that says what the constraint contains.

## Reject two packages with the same C names

C code calls the methods of a `\c_api\` type through a generated header. The names of the header and its functions contain the name that the package is used by. If a program used two different packages with `\c_api\` types by the same name, for example `a/util` and `b/util`, the compiler accepted it. But it kept the header of only one of the packages, and a call from C could run the function of the other one.

If one package has C files and uses both, the compiler now reports an error at the later `use`. To fix it, use one of the packages by a different name.

Before:

```pony
use "a/util"
use "b/util"
```

After:

```pony
use "a/util"
use b_util = "b/util"
```

The names for a package that you use now start with `p_`. Change the C code for the renamed package too. It has to include `p_b_util_export.h` and call the functions that start with `p_b_util_`.

Characters that aren't valid in a C name become underscores, so `a-b` and `a_b` have the same header too. It's also an error if the names of two headers differ only in case, or if a function of both packages gets the same name in C. Two methods of one package can also get the same C name if you use that package by two names. To fix any of these errors, change the name in one `use`.

Two packages can each use a different package called `util`. Each package that has C files gets a header for the `util` that it uses.

## Fix slow compilation of nested type aliases that repeat an alias in an intersection

`ponyc` could take a very long time to compile a method with a parameter whose type was built from several levels of aliases, when each level used the one below twice in an `&`:

```pony
trait T1
trait T2

type A0 is (T1 val & T2 val)
type A1 is (A0 & A0)
type A2 is (A1 & A1)
// and so on
```

Each level took about four times as long as the one below it, and a method with an `A13` parameter took 45 seconds to compile. It now takes about a second.

Very deep aliases are still slow in some uses, such as when the program calls the method: past that depth, each level takes about twice as long as the one below it. A `match` on a type like this, or a type parameter constraint that uses one, still takes about four times as long for each level.

## Fix field initialisers using the type parameters of constructors

A field initialiser could use the type parameters of a constructor. This compiled as long as each constructor had a type parameter called `Bar`:

```pony
class Foo
  let x: Any = Array[Bar]

  new create[Bar]() => None
```

It could also not reuse the names of those type parameters. A lambda or an object literal in the initialiser could not have a type parameter called `Bar`:

```pony
class Foo
  let x: Any = {[Bar](b: Bar) => None}

  new create[Bar]() => None
```

A field initialiser is not part of any constructor. The first program is now an error, "can't find definition of 'Bar'", and the second one compiles.

In a constructor's own code, a type parameter of a lambda type, or of a lambda or object literal inside another one, now can't have the name of one of the constructor's type parameters, or a name that differs from one only by case. The same goes for every other method. `ponyc` used to accept the name when the lambda type or the outer literal didn't use the constructor's type parameter:

```pony
class Foo
  new create[Bar]() =>
    {() => {[Bar]() => None}}
```

This is now an error, "can't reuse name 'Bar'". Give one of the two another name:

```pony
class Foo
  new create[Bar]() =>
    {() => {[Baz]() => None}}
```

## Report an error in a field initialiser once

`ponyc` reported an error in a field initialiser again for each constructor of the type. With two constructors, this program had the same error twice, at the same position:

```pony
class Foo
  let x: U64 = nope

  new create() => None
  new other() => None
```

Each error is now reported once.

## Fix partial applications clashing with the names in a file

A partial application could fail to compile because of the names of the target method's parameters. This happened when a `use` alias in the file had the same name as a parameter, or a name that differs from it only by case. This program failed with "can't reuse name 'value'", and the error pointed at `Array.push` in the standard library:

```pony
use value = "collections"

actor Main
  new create(env: Env) =>
    let a = Array[U8]
    let f = a~push()
    f(1)
```

An alias called `apply` or `create` had the same effect on every partial application in the file. A method with a parameter called `apply` or `create` could not be partially applied at all.

All of these compile now. You can still pass a parameter by name when you call the result of a partial application, for example `f(where value = 1)`.

The arguments that you bind are no longer fields of the result. You could read them, and assign them to change what the next call passes. Both are now an error, "couldn't find 'first' in anonymous type". Before:

```pony
primitive Math
  fun sub(first: I64, second: I64): I64 => first - second

actor Main
  new create(env: Env) =>
    let f = Math~sub(10)
    env.out.print(f.first.string())
    f.first = 20
    env.out.print(f(1).string())
```

Keep the value in a variable of your own, and make another partial application for another value:

```pony
primitive Math
  fun sub(first: I64, second: I64): I64 => first - second

actor Main
  new create(env: Env) =>
    let first: I64 = 10
    env.out.print(first.string())
    let f = Math~sub(20)
    env.out.print(f(1).string())
```

## Fix FFI calls in object literals and lambdas ignoring the `ifdef` around them

If you wrote an object literal or a lambda in an `ifdef`, an FFI call in its code didn't use the condition of that `ifdef`. The compiler looked for a declaration of the function for every platform. This failed to compile with "No FFI declaration found for '@getpid' in config: bsd":

```pony
use @getpid[I32]() if linux

actor Main
  new create(env: Env) =>
    ifdef linux then
      let pid = {(): I32 => @getpid()}
      env.out.print(pid().string())
    end
```

It now compiles. If you put a second `ifdef linux` in the lambda to work around this, that still works.

The `_init` and `_final` methods of an object literal in an `ifdef` for another platform don't run any more.

You also couldn't pass a new object to an FFI function if its constructor returns an `iso` and the parameter is a `ref`, `val` or `box`, or `consume` an `iso` for such a parameter. You can now, as for any other function:

```pony
use @set_handler[None](handler: Handler ref)

class Handler

actor Main
  new create(env: Env) =>
    let h: Handler iso = Handler
    @set_handler(consume h)
```

You can give any `Pointer` or a `USize` to an FFI parameter of type `Pointer[None]`. That now also works if the declaration uses a type alias for `Pointer[None]`.

The compiler now reports an error if the argument for a declared parameter, or the result of an FFI function, is a tuple behind a type alias. It already did that for a tuple without an alias. With an alias, C could get each element as a separate argument. Pass the elements one by one instead:

```pony
type Pair is (I64, I64)

// Before
use @take[None](x: Pair)

// After
use @take[None](x: I64, y: I64)
```

For a result, use a struct. If C returns the struct by value, add `\by_value\`:

```pony
use @make[Point \by_value\]()

struct Point
  var x: I64 = 0
  var y: I64 = 0
```

## Fix pony-lsp and other tools running out of memory on some compile errors

A compile error with many details (the lines that `ponyc` prints under `Info:`) could make pony-lsp use up all of your memory and crash. A value that doesn't fit a union of about ten interfaces was enough. The memory for an error doubled with each of its details. Each detail now takes the same small amount of memory. The same could happen in pony-lint and pony-agent-server, and in your own programs that use the `pony_compiler` library.

If you use the `pony_compiler` library, an `Error` in the `infos` of another `Error` now has empty `infos`. Before, it had copies of the details that came after it. All details are still in the `infos` of the error itself.

## Fix `--thin-lto` rejecting `\noalloc\` methods that call another package

With `--thin-lto`, a `\noalloc\` method couldn't call a method in another package if that method was big or marked `\noinline\`. You got an error that said that your method performs an FFI call, even if the other method did nothing but arithmetic:

```
function 'P_box_go_WW' is marked \noalloc\ but performs an FFI call
```

These programs now compile with `--thin-lto`, as they already did without it. If the method in the other package does allocate, the error now says so.

## Fix `pony-lint` skipping most rules in subdirectories

When you gave `pony-lint` a directory, it skipped most rules for each package that was in a subdirectory of another package. It only ran the few rules that check plain text, such as `style/trailing-whitespace`. For example, with the same long line in `a/a.pony` and `a/b/b.pony`, it reported only the first one:

```
$ pony-lint a
a/a.pony:9:81: error[style/line-length]: line exceeds 80 columns (99)
```

`pony-lint` now runs every rule on every package that it finds. If you lint a project that has packages in subdirectories, you can get reports for code that you haven't changed. To lint a subdirectory in a different way, put a `.pony-lint.json` in it.

## Fix wrong `style/control-structure-alignment` reports after a match guard

`pony-lint` took the `if` of a match guard for the start of an `if` block. In code such as this, it took a later `end` for the one that closes the `while`. It could then report that `end` as misaligned, or miss a `while` whose own `end` was in the wrong column:

```pony
while true do
  match x
  | let n: U8 if n > 1 => foo()
  end
end
```

A character literal with a double quote in it, `'"'`, could cause the same kind of report. Both are fixed.

## Fix bare lambdas and `__loc` clashing with `use` aliases

A bare lambda failed to compile in a file with an alias called `create`, with "can't reuse name 'create'". `__loc` failed in a file with an alias called `create`, `file`, `line`, `pos`, `type_name` or `method_name`. That included each call of a method that has `__loc` as a default argument. For example, this did not compile:

```pony
use file = "files"

actor Main
  new create(env: Env) =>
    env.out.print(__loc.line().string())
```

Names that differ from these only by case had the same problem. A bare lambda also couldn't have a parameter, a local or a method called `create`, as in `@{(create: U32): U32 => create}`. All of these compile now.

Bare lambdas, `__loc` and partial applications no longer have a `create`. If nothing was captured, `f.create()` gave you the same value as `f`, so use `f`. For a partial application with a receiver or bound arguments, `create` took those and made a new partial application:

```pony
class Adder
  let _n: U64
  new create(n: U64) => _n = n
  fun add(m: U64): U64 => _n + m

actor Main
  new create(env: Env) =>
    let f = Adder(1)~add()
    let g = f.create(Adder(100))
    env.out.print(g(1).string())
```

Write that second partial application instead:

```pony
class Adder
  let _n: U64
  new create(n: U64) => _n = n
  fun add(m: U64): U64 => _n + m

actor Main
  new create(env: Env) =>
    let f = Adder(1)~add()
    let g = Adder(100)~add()
    env.out.print(g(1).string())
```

These values are also no longer a subtype of an interface that has a `create`, such as `interface val Makeable` with `new val create()`. So you can't assign them to it, or use them where a type parameter asks for it.

## Fix a missing `else` counting when nothing can reach it

When a `repeat` or a `try ... then` has no `else`, `ponyc` adds an `else None` to it. That `else` is only part of your program if something can reach it. In two cases, `ponyc` counted it when nothing could.

The first case is a `repeat` that always leaves the loop through a `match` in its body. A `continue` in the condition added `None` to the type of the loop, but the condition can never run. This program was rejected, and it compiles now:

```pony
actor Main
  new create(env: Env) => None

  fun f(b: Bool, c: Bool): U8 =>
    let x: U8 =
      repeat
        match b
        | true => break U8(1)
        | false => return 0
        end
      until
        if c then continue else true end
      end
    x
```

The second case is a `try ... then` with a body that can't raise an error. Its type no longer includes `None`, so this compiles now:

```pony
let x: U8 = try U8(1) then None end
```

`ponyc` also finds more code that can't run. Here, the body always returns, so `f = 1` is now "unreachable code":

```pony
class C
  var f: U8 = 0

  fun ref g() =>
    try
      return
    then
      None
    end
    f = 1
```

Delete such code. This program does the same:

```pony
class C
  var f: U8 = 0

  fun ref g() =>
    try
      return
    then
      None
    end
```

If you have a `try ... then` with a body that can't raise an error, code that expects the `None` can now be an error too:

- For a `match` on the result with a case for `None`, or with an `else` that only `None` could reach, delete the case or the `else`.
- For `is None` or `as U8` on the result, delete the test or the cast.
- For `var x = try U8(1) then None end` with a later `x = None`, give the variable a type: `var x: (U8 | None) = ...`.

If the body also always jumps away, the `try` has no value. You can't use it as one, as in `f(try return then None end)`, and it can't be the end of a `then` clause. Write the jump as a statement of its own instead.

If a `try` that always jumps away is the body of a `repeat`, the `until` condition can't run. A `break` with a value in it no longer adds to the type of the loop, and `break 7` there is an error, because nothing gives the `7` a type. Write `break U8(7)`, or `until true`.

A `break` with a value in a condition that can't run could also crash the compiler when the condition had a `continue` too. That's fixed.

## Fix pony-lsp leaving out parts of types and signatures

Hover and signature help in pony-lsp left out some parts of types and signatures. They now show them:

- The left side of a viewpoint type, if it's `this` or a type parameter. `Array.apply` looked like it returned an `A`. It returns a `this->A`.
- `^` and `!`. A method that returns a `String iso^` looked like it returned a `String iso`.
- The capability set in a constraint. `Any #read` was shown as `Any`.
- The `?` of a partial method or constructor, and the `@` of a bare function.

They also no longer show two things that aren't in your code. The type parameter in `class Array[A]` was shown as `[A: A]`, and lambda types had a list of type arguments at the end.

## Fix pony-lsp scanning your home directory when Kate starts it

With Kate's default settings, pony-lsp scanned your whole home directory for Pony packages before it answered anything. If your project was outside of your home directory, pony-lsp didn't read its `corral.json`, so you could get errors that a package can't be loaded. pony-lsp now only scans the folders that Kate says are open.

It also follows changes now. If you add or remove a folder while your editor is running, pony-lsp scans the new one and compiles your open files again if their dependencies changed. When you remove a folder, the errors of its projects go away once you've closed their files.

If your editor doesn't send any folder, you can't rename until it does. Kate and Helix do that if you open a file that isn't in a project.

## Fix equivalent types being treated as different types, and different types as one

You can write one type in more than one way. `Box[(U8 | None)]` and `Box[(None | U8)]` are the same type. With `type List is (None | Array[List])`, so are `Box[List]` and `Box[(None | Array[List])]`. The type checker accepted one where the other was expected, but the running program treated them as two types. A `match` could take the wrong branch, and with an exhaustive `match`, that meant reading an object as if it were another type:

```pony
class Box[T]
  let n: USize = 42

actor Main
  new create(env: Env) =>
    let u: (Box[(U8 | None)] | String) = Box[(U8 | None)]
    match u
    | let b: Box[(None | U8)] => env.out.print("Box: " + b.n.string())
    | let s: String => env.out.print("String of size " + s.size().string())
    end
```

This printed `String of size 42`. It now prints `Box: 42`.

The opposite could happen too. Two different types could be treated as one when a type alias was inside its own type argument, or when a recursive type alias had different type arguments. With `type Id[X] is X`, `Array[Id[Array[Id[String]]]]` and `Array[Id[Array[Id[U32]]]]` were mixed up, so a `match`, an `iftype` or a method call could use the code for the wrong one.

An actor could also handle a message wrongly. With `let w: Worker[(None | U8)] = Worker[(U8 | None)]`, a message sent through `w` could run a different behavior, crash the program or do nothing, unless the program sent the same message to a `Worker[(U8 | None)]` somewhere else.

Different ways of writing one type are now one type in the running program, with the exceptions below. That includes generic primitives, so `P[(String | None)] is P[(None | String)]` is now true. It also includes lambda types and interfaces with the same methods.

If you use interfaces with no methods as markers, they no longer keep types apart. The type checker already treated `Door[Open]` and `Door[Closed]` as one type here. A `match` on an `Any` with a case for each used to tell them apart, and now it always takes the first case:

```pony
interface Open
interface Closed
class Door[State]
```

Use primitives as the markers instead, and each `Door` takes its own case:

```pony
primitive Open
primitive Closed
class Door[State]
```

`ponyc` limits how big a type can get and how deeply it can nest, so that it doesn't run forever on a class that uses itself with an ever-growing type argument. Those limits missed growth through a type alias. `ponyc` compiled this program, but it mixed up the types past the first few:

```pony
type Batch[X] is Array[X]

class Stream[A]
  fun batched(n: USize): USize =>
    if n == 0 then 0 else 1 + Stream[Batch[A]].batched(n - 1) end
```

It's now an error, as it already was with `Array[A]` in place of `Batch[A]`. A type argument that doesn't grow can also reach the limits now, if it has 32 or more generic aliases nested inside each other, or 10 or more of an alias like `type OrArray[X] is (X | Array[X])` that uses its type parameter twice. Fewer are enough if there are other generic types around or inside them, or if the alias uses its type parameter more often.

Some types that the type checker accepts for each other are still separate in the running program, and a `match` between them can still take the wrong branch. The main ones are a type argument with `X iso!` where the other type has `X tag`, and one with `X trn!` where the other has `X box`. The reverse is still true of types that differ only in a `^`: `Box[String iso]` and `Box[String iso^]` are one type in the running program.

## Fix `--sysroot` builds linking the build machine's file when the sysroot lacks one

Some libraries in a sysroot are linker scripts, which are text files that name other files by absolute path. glibc's `libc.so` is one, and it names `/usr/lib/libc.so.6`. With `--sysroot`, that means the file in the sysroot. If it wasn't there, `ponyc` linked the file with the same path on the build machine, without telling you.

Now you get an error that names the missing file:

```
cannot find /usr/lib/libc.so.6 inside /path/to/sysroot
```

If your build gets this error, your sysroot is incomplete, or its linker scripts name files outside it. Add the missing file to the sysroot. If the error names a path in `/lib`, a symbolic link may be missing that a root filesystem unpacked from packages doesn't have. Make it a relative link, such as `ln -s usr/lib /path/to/sysroot/lib`. A link to `/usr/lib` would lead to the build machine's files again.

Paths that already start with the sysroot, as in Debian's cross-compilers, work as before.

## Fix C passing wrong arguments to Pony methods on RISC-V

When C code called a Pony method through a pointer from `addressof`, the method could get wrong values on 64-bit RISC-V. It happened when the method took more than eight integers and pointers, counting the receiver, or more than eight floating-point numbers. A `U128` or an `I128` counts as two integers. If you compile for a processor with floating-point registers but with an ABI that doesn't use them, such as `--abi=lp64`, a single floating-point argument was enough.

```pony
use @call_sub[U64](receiver: Sub, f: Pointer[None])

class val Sub
  // With the receiver, h is argument 9 and i is argument 10.
  fun apply(a: U64, b: U64, c: U64, d: U64, e: U64, f: U64, g: U64, h: U64,
    i: U64): U64 =>
    h - i

actor Main
  new create(env: Env) =>
    let sub: Sub = Sub
    env.out.print(@call_sub(sub, addressof sub.apply).string())
```

If `call_sub` calls `f` with 10 for `h` and 3 for `i`, this now prints 7 on RISC-V too. Bare functions, bare lambdas and other platforms were never affected.

## Fix pony-lsp not finding some dependencies in corral.json

pony-lsp showed `can't load module` for some dependencies in your `corral.json`, even though your program built with corral. It now finds these:

- Local dependencies outside of your project, such as `../lib` or an absolute path.
- Dependencies in a subdirectory of a repository, such as `github.com/x/y.git/sub`.
- All dependencies of a project that lists a package that doesn't exist. pony-lsp now only ignores that package.

A dependency on another computer, such as `\\host\share\lib`, is still ignored, unless your project is there too.

## Fix pony-lsp not compiling anything for some editors

pony-lsp waits for the settings from your editor before it compiles. If your editor could tell pony-lsp that settings changed, but couldn't be asked for them, pony-lsp waited until you changed a setting. It now starts without settings in that case.

If you change `defines` or `ponypath` while your editor is running, pony-lsp now compiles your open files again. Before, you didn't see a difference until something else was compiled, for example because you saved a file. If you remove a setting, it no longer stays in effect.

## Fix RISC-V programs that never exit

On 64-bit RISC-V, a program that was compiled without `--debug` could keep all of its scheduler threads busy when it had nothing left to do, and never exit. It happened when `ponyc` found the runtime's bitcode, `libponyrt.bc`, for RISC-V. Programs now exit when they're done, and threads with no work go to sleep.

The runtime also no longer reads the CPU's cycle counter on RISC-V. Current Linux kernels treat that as an illegal instruction unless the `kernel.perf_user_access` setting is 2, so a program could crash.

## Make an `else` that a `repeat` loop can never run an error

The `else` of a `repeat` loop runs only after a `continue`, or a `break` without a value, that can run in the loop's body or condition. Without one, a written `else` never runs, but the compiler accepted it. It even used the type of its value for the loop's type. That `else` is now the error "unreachable code":

```pony
actor Main
  new create(env: Env) =>
    let n: (U32 | String) =
      repeat U32(1) until true else "never" end
    env.out.print(n.string())
```

Leave out the `else`. The loop then has only the type of its body:

```pony
actor Main
  new create(env: Env) =>
    let n: U32 = repeat U32(1) until true end
    env.out.print(n.string())
```

If you want a value for a loop that ends early, give the `break` a value.

An `until` condition that never runs, because the body always leaves the loop, is still allowed. An error or a send in it no longer counts for the code around the loop. If it was the only thing that could raise an error, the compiler now tells you that a `try` around the loop "never results in an error", or that the method "is marked as partial but the function body cannot raise an error":

```pony
actor Main
  new create(env: Env) =>
    try
      repeat
        env.out.print("once")
        return
      until check()? end
    end

  fun check(): Bool ? => error
```

Remove the `try` or the `?`. The other way around, a method with such a loop no longer needs a `?`.

The compiler also no longer reports a variable that is consumed or not assigned in a condition that never runs. This program was rejected with "can't use a consumed local or field in an expression", and compiles now:

```pony
actor Main
  new create(env: Env) =>
    let s: String iso = "once".clone()
    repeat
      env.out.print(consume s)
      return
    until s.size() > 10 end
```

## Fix pony-doc leaving out #any and #alias

pony-doc documented the constraint in `class Pub[A: Any #any]` as `Any`, which means `Any tag`. It did the same for `Any #alias`. It now shows both, like it already did for `#read`, `#send` and `#share`.

## Fix signature help in pony-lsp for partial applications and default values

Signature help showed a constructor that isn't in your code, such as `new create($1$2: U32 val, $1$3: Adder ref)`, while you wrote the arguments of a partial application like `adder~add(1)`. It now shows `add`. You could also get such a constructor on `adder` in `adder~add()` and on an object literal without fields. There, you now get the call around it, if there is one.

A call that leaves out all of its arguments, such as `add()` when every parameter has a default value, had no signature help. Now it does.

With the cursor on a default value in the declaration of a method, you could get the signature of that method, as if you were calling it. That no longer happens.

## Fix crashes when a function provides a behavior

A `fun tag` can provide a behavior of an interface or a trait. If generic code called that behavior and the type argument was an actor with the function, `ponyc` crashed:

```pony
interface tag Runs
  be run(x: String)

actor A
  fun tag run(x: String) => None

actor Main
  new create(env: Env) =>
    go[A](A)

  fun go[T: Runs tag](a: T) =>
    a.run("hi")
```

The same happened when a default method body from an interface or a trait called the behavior on an actor with the function. The call now runs the function.

If the call ran a function of a class, the program compiled. But in a chained call whose value was used, as in `let x = make() .> run("hi")`, the garbage collector could free the object that `make()` returned while the program was still using it. That object now stays alive. The garbage collector no longer runs during a call like that, so a long-running call can use more memory than before.

## Fix pony-lsp treating default values as part of the methods that use them

If a call left out an argument with a default value, pony-lsp treated the default value as a part of the method with the call, even though it's written where the parameter is declared. That caused several problems, and they no longer happen:

- The call hierarchy showed a call in the default value in the wrong method, at a position outside of it. The method that declares the parameter could be missing.
- The range of the method with the call could end in another method. Folding it hid too much, and the outline and the selection were wrong.
- Inlay hints between the call and the declaration were missing.

If you use the `pony_compiler` library, `AST.visit` no longer visits the default arguments that the compiler copied into a call. It still visits the default value of the parameter.

## Fix valid method calls on intersection types being rejected

A value of an intersection type has the methods of every type in it. For a call that writes its type arguments, the compiler checked only one of those methods. If that one couldn't take the type arguments, the call was an error, even when another type in the intersection had a method that could. In this example, the constraint of `NeedsNew.f` has a constructor, so `f` needs a concrete type as its type argument, and `Make` is an interface. `TakesAny.f` takes any type argument, so the call is valid:

```pony
interface val Make
  new val create()

interface NeedsNew
  fun f[A: Make val](): (U32 | None)

interface TakesAny
  fun f[A: Any val](): (U32 | String)

primitive Call
  fun apply(x: (NeedsNew box & TakesAny box)): (U32 | String) =>
    x.f[Make val]()
```

This call was an error, but it compiled with the types in the other order: `(TakesAny box & NeedsNew box)`. Both now compile.

A call on a union that contains an intersection, such as `((A & B) | C)`, had the same problem, also without type arguments. The compiler checked only one method for `(A & B)`. The call was an error when the signatures of that method and `C`'s weren't compatible, even when those of the other method and `C`'s were. The call now compiles if either method is compatible.

For a method with type parameters, this works only when the call writes at least one type argument. When the compiler infers them all from the arguments of the call, or uses the defaults for all of them, it still checks only one of the methods.

The `\noalloc\` check had a related problem. A `\noalloc\` method could make a generic call on an intersection when only one type's method was `\noalloc\`, even if that method couldn't take the call's type arguments. The object could then run a method that allocates. That call is now an error.

## Fix pony-lsp leaving guards and default values out of signatures

Hover and signature help in pony-lsp didn't show the default values of parameters and type parameters, so you couldn't see which arguments you can leave out. They now show each default value as you wrote it, or `...` if it has more than one line.

Hover on the declaration of a method didn't show its guard. Now it does, for example `iftype A <: U8 val`.

If you called a method that has specialized versions, such as `Array.clone`, there was no hover and no signature help. You now get those of the version without a guard.

## Fix C code compiled by ponyc using the wrong calling convention on Apple silicon

When compiling for Apple silicon Macs, `ponyc` compiled C code with a different calling convention from the one macOS uses. This affected C shims and calls that pass or return a struct with `\by_value\`.

A C shim that used `va_arg` failed to compile with "the embedded clang crashed". Other code compiled, but could get wrong values with no error. In a call with `\by_value\` structs, the C function could receive the wrong value for a small struct, for an argument that comes after one, or for an `I8`, `U8`, `I16` or `U16`. A shim could pass the wrong value for a small struct, a `char` or a `short` to a function in a C library, or return the wrong `char` or `short` to C library code that called it.

`ponyc` now uses Apple's calling convention for this code. If you worked around the problem with `--abi=darwinpcs`, you no longer need it.

With Apple's calling convention, your Pony declaration of a C shim has to match the size and signedness of each C parameter that's smaller than an `int`. If C calls a Pony function that returns a value that small, the function's result type has to match the C type in the same way. If you use `U8` for a C `char`, for example, C can now get a positive number where it used to get a negative one. If you use `I32` for a C `short`, C can now get a number that doesn't fit in a `short`. For an argument, this happens only in an optimized build. For a result, it also happens with `--debug`. C libraries already behaved this way. Declare a `char` as `I8`, a `short` as `I16` and a `bool` as `Bool`:

```pony
// int to_int(char c) { return c; }

// Before
use @to_int[I32](c: U8)

// After
use @to_int[I32](c: I8)
```

On 32-bit Arm and RISC-V, an optimized program could also get a number outside the range of the declared type from a `\by_value\` call. This happened if the C function returns a `char` or a `short` and your declaration has the wrong signedness. For example, with `U8` for a C function that returns a `signed char`, `.u32()` on the result could give 4294967240 instead of 200. The result is now always in the range of its declared type.

A `\by_value\` call declared to return `Bool` can also give a different result now if the C function returns a number instead of a `bool`. On x86-64, for example, a C function that returns 2 gave `true` before and gives `false` now. Declare the result as the number's type, such as `U8`, and compare it with 0.

## Fix release builds rejecting some `\noalloc\` calls through a trait

A `\noalloc\` method can call another `\noalloc\` method through a trait. Some of these calls type checked, but failed at link time in a release build. This happened with a trait that five or more types in the program implement:

```pony
trait T
  fun \noalloc\ f(): U64

class C1 is T
  fun \noalloc\ f(): U64 => 1

// C2, C3, C4 and C5 look the same.

primitive P
  fun \noalloc\ call(t: T): U64 => t.f()
```

The error said `function 'P_box_call_oW' is marked \noalloc\ but performs an indirect call (bare lambda)`, although the program has no bare lambda. It could also happen with fewer types, for example when the method was a bare method or had a tuple of numbers as a parameter. These programs now compile.

A `\noalloc\` method can also call a method that isn't `\noalloc\`, if that method doesn't allocate. If such a method makes a call through a trait, an interface, a union or an intersection, release builds look into each method that the call can run. If one of them allocates, the error no longer mentions a bare lambda. It names that method, as in `performs a heap allocation in 'C$box_m_Qo', which a virtual call can run`.

## Check a trait's default `_final` in the trait

A `_final` can't create actors or send messages. If a trait has a default `_final` that does, you only got the error when a type used the trait and didn't have a `_final` of its own. Now you get it for the trait, once, also if nothing uses the trait.

A provider can replace any method of a trait with one that sends a message. So a call on `this` in a trait's `_final` is an error too, whatever the method does in the trait and in the providers. This compiled before if `close` didn't send anything in the types that use `Resource`:

```pony
trait Resource
  fun tag close() => None
  fun _final() => close()

class File is Resource
```

Write the `_final` in the types that need it. There, the compiler knows which `close` it calls:

```pony
trait Resource
  fun tag close() => None

class File is Resource
  fun _final() => close()
```

The check covers every `iftype` branch and specialization of the trait's `_final`, also one that the types in your program never use. This is an error now, although `File` never runs the branch that sends:

```pony
actor Log
  be closed() => None

trait Resource[A: Any val]
  fun _final() =>
    iftype A <: U8 then Log.closed() end

class File is Resource[String]
```

Calls on a concrete type, such as a primitive with the code to clean up, still work in a trait's `_final` if they don't send anything.

## Fix compiling object literals and lambdas for another platform

If you choose between two object literals or lambdas with an `ifdef`, only the one for the platform you compile for can be used. The compiler put the code of both in the program. This didn't link on Linux, because `only_windows` doesn't exist there:

```pony
use @only_windows[I32]()

actor Main
  new create(env: Env) =>
    let a =
      ifdef windows then
        {(): I32 => @only_windows()}
      else
        {(): I32 => 5}
      end
    env.out.print(a().string())
```

The code of the other literal is left out now.

## Fix compiler crash on a field whose type is a union with a redundant member

The compiler crashed if a field had a union type with a member that adds nothing, and you used the field in a type that comes before the field's class. In this program, `(A & C)` adds nothing to `C`:

```pony
interface A
  fun a() => None

interface C
  fun c(): U32

class X
  fun c(): U32 => 5

actor Main
  new create(env: Env) =>
    env.out.print(Holder.x.c().string())

class Holder
  let x: ((A & C) | C) = X
```

It compiles now, wherever `Holder` is.

If the union was in a tuple, as in `var t: ((U8 | U8), U8)`, the program could compile. Then it read wrong values, crashed, or overwrote the fields after `t`.

## Fix pony-lsp ranges of methods that reach into other methods

The range of a method in pony-lsp could end far below the method. If you folded it, other methods disappeared too. The outline of your editor could show the wrong method, and expanding the selection could jump to another method. This happened, for example, if a variable got its type from a method further down in the file, or if the method had an empty string in it.

Some code could not be folded, or not completely. If a method ended with a docstring, the fold stopped at the first line of the docstring. If the last type in a file had a lambda, an object literal or a lambda type in it, the fold of that type stopped there, and the methods after it had no fold. All of these now fold completely.

If you use the `pony_compiler` library, `AST.end_pos` and `AST.span` now return the right end for string literals. It was wrong for empty strings, for triple-quoted strings and for strings with more than one line, and it was missing for a string at the end of a file.

## Fix lambda types missing their type parameters in errors

If a lambda or a lambda type had type parameters, compiler errors showed it without them. For example, an error showed `{[X: Any val](X): X} val` as `{(X): X} val`, so nothing told you what `X` is. Errors now show the type parameters, with their constraints and default types.

A lambda type inside another lambda type was shown as `lambdatype`. Errors now show the whole type. For a lambda, they also show the capability of its receiver, as in `{ref(U8)}`.

Hover and signature help in pony-lsp and the documentation from pony-doc had the same problems. They're fixed there too.

## Fix parentheses around a receiver changing what an expression means

Putting parentheses around the receiver of a `.`, `~`, `.>` or a call could change what your program did, or make `ponyc` reject it. Now `(x).foo()` means the same as `x.foo()`, apart from the exceptions at the end of this note.

Parentheses around a type name made an extra object. This program printed `create` twice, and now prints it once:

```pony
use @printf[I32](fmt: Pointer[U8] tag, ...)

class C
  new create() => @printf("create\n".cstring())

actor Main
  new create(env: Env) =>
    let c = (C).create()
```

Calling a type name in parentheses could run a different method. If `create` has parameters and all of them have defaults, `(C)(3)` meant `C.create().apply(3)`. It now means `C.create(3)`, the same as `C(3)`. That is an error if the argument only fits `apply`. If you want the old behavior, write it out:

```pony
// Before
(C)(3)

// After
C.create()(3)
```

`ponyc` also rejected these valid programs, which now compile:

```pony
class C
  var i: I32 = 0
  var s: String
  var b: String iso = recover String end

  new create() =>
    // Assigning a field through `(this)` in a constructor
    (this).s = "a"

  fun get(): I32 => i

  // Consuming a field through `(this)`
  fun ref consumed() => b = P.pass_through(consume (this).b)

primitive P
  fun pass_through(s: String iso): String iso^ => consume s

  // Calling a method on an object from outside a `recover`
  fun recovered(c: C ref): I32 => recover val (c).get() end

  // Calling a method on an array literal without a written element type
  fun iterate(): Iterator[U8] => ([1; 2]).values()

  // Parentheses around the method instead of the receiver
  fun called(c: C): I32 => (c.get)()
```

Parentheses still make a difference in these cases:

- A local or field that has a declared type but no value, because it isn't assigned yet or was consumed, can be used to call a constructor of that type: `let x: C = x.create()` compiles. This doesn't work with parentheses around the local or field, around `this`, or around the method, so `let x: C = (x).create()`, `f = (this).f.create()` and `f = (f.create)()` are still errors when `x` or `f` has no value.
- A negation outside the parentheses doesn't count when a number's range is checked. `let i: I8 = -(128)` and `let i: I8 = (128).neg()` are still errors, because 128 is out of range for an `I8`. `let i: I8 = -128` and `let i: I8 = 128.neg()` compile.
- Calling a partial application in parentheses, as in `(x~foo)(1)`, is still an error. `x~foo(1)` makes a partial application, and `x.foo(1)` calls the method.
- A package name can't be in parentheses: `(pkg).C.create()` is still an error.

## Fix release builds rejecting some valid `\noalloc\` methods

`DoNotOptimise.apply` and `DoNotOptimise.observe` don't allocate, but release builds rejected a `\noalloc\` method that called one of them:

```pony
primitive P
  fun \noalloc\ keep(x: U64): U64 =>
    DoNotOptimise[U64](x)
    x
```

The error at link time said `performs an indirect call (bare lambda)`, or `performs an FFI call` with `--thin-lto`.

With `--thin-lto`, a `\noalloc\` method that called another one through a trait could fail with `performs an FFI call` too. That happened when the compiler could tell which type the call was for, that type was in another package, and its method called another method there.

All of these programs now compile.

## Fix C shims compiled with the wrong defaults for the platform

`ponyc` compiled the C files in a package with different defaults than the C compiler of the platform.

**Math errors on Linux with glibc and on Windows.** C code that checked `errno` after a call to a math function such as `log` or `sqrt` could miss an error. `errno` is now set.

**`char` on ARM and RISC-V, except on macOS and Windows.** `char` was signed. It's now unsigned, as it is in the C libraries on those systems. C code that depends on a signed `char` behaves differently now:

- A `char` that holds the result of `getchar()` is never equal to `EOF`. Use an `int` for it.
- A `char` can't hold a negative number. Use a `signed char`.
- In the Pony declaration of a C function in a shim, a plain `char` now matches `U8` on these systems. It still matches `I8` on the others. To use one declaration everywhere, write `signed char` in the C code for `I8`, or `unsigned char` for `U8`:

```c
// Before
int to_int(char c) { return c; }

// After
int to_int(signed char c) { return c; }
```

```pony
use @to_int[I32](c: I8)
```

**Type punning on Windows.** In a release build, C code that wrote a value through a pointer to one type and read it through a pointer to another could get an old value. Microsoft's compiler allows this, and it works now.

**macOS.** Macros such as `TARGET_OS_OSX` weren't defined unless the file, or a header that it uses, included `TargetConditionals.h`. An `#if` could then pick the wrong branch without an error. Code that uses blocks, as many of Apple's APIs need, didn't compile. Both work now.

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

## Fix pony-lsp call hierarchy showing the wrong caller

The call hierarchy in pony-lsp showed a call in a lambda as a call by `apply` in a type like `$1$6`, which isn't in your code. The caller is now the method that you wrote the lambda in, and the calls in the lambda are in the outgoing calls of that method.

A call in the initializer of a field of a class, actor or struct was shown as a call in a constructor. The caller is now that type.

The methods of an object literal had a generated type name too. It's now `object literal`, also in the type hierarchy.

## Fix wrong matches and crashes when a method's types differ from its trait's

A type can implement two traits that declare different types for one method, if its own method accepts both. When both traits' methods took a tuple, a call through one trait could give the method a tuple with the element types of the other. Here, both calls returned `"foo"`:

```pony
class val Foo

trait val T1
  fun f(p: (String, U8)): String

trait val T2
  fun f(p: (Foo, U8)): String

class val C is (T1 & T2)
  fun f(p: Any val): String =>
    match p
    | (let s: String, _) => s
    | (let x: Foo, _) => "foo"
    else
      ""
    end

actor Main
  new create(env: Env) =>
    let t1: T1 = C
    let t2: T2 = C
    env.out.print(t1.f(("a", 1)))
    env.out.print(t2.f((Foo, 2)))
```

The first call returns `"a"` now. A call like this could also crash the program. So could a call if the traits' methods took different unions with a number in them, or returned different tuples. Behaviors had the same problems. So did a lambda used as two function types, and a type that implements one generic trait with two different tuple types as its type argument.

When a method raised an error in a call through a trait, the program could also crash, or continue as if there were no error. This happened if the trait's method returned a tuple or a number and the type's own method returned a union, such as a union of tuples. It also happened if only an element of a returned tuple differed in this way. For example:

```pony
trait val T
  fun f(): (Any val, U8) ?

class val C is T
  fun f(): ((Foo, U8) | (String, U8)) ? => error
```

The caller gets the error now.

A call through a trait or a union could also crash, or run a method of the wrong class, if a program used one generic class or trait with both an `iso` and an `iso^` type argument, even without a tuple. Here, naming `Page[String iso^]` was enough to break the call through `Text[String iso]`:

```pony
trait Text[A]
  fun text(): String

class Page[A] is Text[A]
  fun text(): String => "text"

actor Main
  let _page: (Page[String iso^] | None) = None

  new create(env: Env) =>
    let t: Text[String iso] = Page[String iso]
    env.out.print(t.text())
```

The program prints `text` now. A tuple with such a class in it could cause the same crash when it was converted from a union.

## Fix pony-lsp rename overwriting code and missing methods

Rename in pony-lsp could change code that isn't the name. If you renamed a constructor `create`, each `Foo(1)` was replaced with the new name. It was the same for `apply` in `foo(1)`, for `update`, for operator methods such as `add` in `a + b`, and for methods that `for` and `with` call. If you renamed a specialized method (one with an `iftype` guard) from a place where it's called, most of the type was replaced. If you renamed a type parameter, the names of some methods and variables could change too.

Rename now only changes places that have the old name in the source. If you rename a method like `create`, a call like `Foo(1)` stays as it is, and you have to change it yourself. The compiler usually reports these calls. It doesn't if the type gets another method with the old name, like the `eq` from `Equatable`. If pony-lsp can't find a declaration with the name in the source, you get an error.

Rename also missed some places. Now it finds all versions of a specialized method. It finds the declaration of a method that a type inherits, and variables in `for`, `with` and `match`. Find references and document highlight had the same problems. For a call like `a + b`, they now show the operator. Go to definition on a call to a specialized method now shows every version.

All versions of a specialized method were missing from the outline and the workspace symbols, and you couldn't fold them. Now each version is there and has a fold.

A call to a specialized method wasn't in the outgoing calls of the method that made it, and only the first version listed its callers. Now the outgoing calls have every version, and every version lists its callers. You can also open the call hierarchy from a call to a specialized method.

## Fix `File.sync` and `File.datasync` reporting an error on success on Windows

On Windows, `File.sync` and `File.datasync` set `errno()` to `FileError` when your data was written to the disk, and left it unchanged when the sync failed. `File.dispose` syncs a file that you wrote to, so it did the same. Now `errno()` is only set if the sync fails, like on the other platforms.

Windows can't sync a file that's open only for reading, such as one from `OpenFile`. A sync of a file like that never worked, and now it sets `errno()` to `FileError`. The same goes for devices such as `NUL`, which you can write to but not sync.

## Fix `_final` being rejected when it can't send a message

A class can implement a trait's behaviour with a function. If the class's `_final` called one of the trait's own methods, and that method called the behaviour, you got the error "_final cannot create actors or send messages". But the call runs the function of the class, which sends nothing:

```pony
trait tag Cleans
  be cleanup()
  fun tag clean_all() => cleanup()

class C is Cleans
  fun tag cleanup() => None
  fun _final() => clean_all()

actor Main
  new create(env: Env) => C
```

This compiles now. The same goes for a constructor that's called on a type parameter of a generic type, as in `A.create()`, if the type argument is a class.

The check also missed some finalisers that do send a message. If a method of a generic type called itself with other type arguments, only the first ones were checked. You get the error for those now.

## Fix an error in the type of an `iftype` condition being reported twice

If the type on the right of an `iftype` condition, or of a method's `iftype` guard, had an error in it, you got the same error twice:

```pony
class G[X: U8]

primitive P
  fun f[A: Any #any]() =>
    iftype A <: G[String] then None end
```

You get "type argument is outside its constraint" once now.

## Fix `match` and `as` reading a tuple with the wrong layout

If you matched a whole tuple through a type alias or a type parameter, you could get garbage or a crash. It happened when the tuple's elements didn't have the same types as the ones in the pattern. This program crashed:

```pony
type X is (Any val, Any val)

actor Main
  new create(env: Env) =>
    let x: (X | None) = (U8(109), U8(110))
    match x
    | let v: X => env.out.print(try (v._2 as U8).string() else "not a U8" end)
    end
```

It prints 110 now. The same goes for `x as X`, and for a value in a pattern whose `eq` takes an `X`.

Taking a tuple such as `X` out of a union can box its elements, because an `Any val` can hold a number. So you can't do that in a `\noalloc\` method anymore. If no element has a type such as `Any val` or `(U8 | None)`, which can hold a number or a tuple, it still works there.

## Fix compiler crash on a method call on a union with `this->` in a parameter

The compiler crashed if you called a method on a union and the parameters of its members' methods had the same type only for the receiver that you have:

```pony
class Holder[A]
  new create() => None

class C
  fun f(x: Holder[this->String ref] ref): String => "C"

class D
  fun f(x: Holder[String ref] ref): String => "D"

actor Main
  new create(env: Env) =>
    let x: (C ref | D ref) = C
    env.out.print(x.f(Holder[String ref]))
```

`x` is a `ref`, so `this->String ref` is `String ref`, and both methods take the same type. This compiles now, and prints `C`.

## Fix C code calling the wrong function instead of a `\c_api\` method

C code called a method of a `\c_api\` type by a name such as `Math_add`. If the type was in a package that the program uses, the name you used the package by was in front. If `ponyc` used the same name internally for something else in the program, C got that instead. In this program, `ponyc` had its own function called `P_box_go_Lib_f_ww`, for the method `go_Lib_f` of `P`:

```pony
// main.pony
use "P_box_go"

primitive P
  fun go_Lib_f(x: I64): I64 => x * 100

actor Main
  new create(env: Env) =>
    env.out.print(P.go_Lib_f(1).string())

// P_box_go/lib.pony
primitive \c_api\ Lib
  fun f_ww(x: I64): I64 => x + 1
```

A C call to `P_box_go_Lib_f_ww` ran `go_Lib_f` with the wrong arguments. In other programs, the names of internal functions and tables for things like garbage collection were the problem, and the program crashed or didn't link. C now calls the method, and its name in C is now `p_P_box_go_Lib_f_ww`, because the names for a package that you use start with `p_`.

The internal names look different because of this. Every name that starts with a type now has a `$` after that type, so `Main_tag_create_aoo` is `Main$tag_create_aoo`. You can see these names in a debugger or a profiler, for example, and in the errors for `\noalloc\` methods. If you use one in a sanitizer suppressions file, write `*` for each `$`, because a `$` ends a pattern there.

One name can't change, because the runtime uses it: `Main_runtime_override_defaults_oo`. If `Main` is a `\c_api\` actor with an exported method called `runtime_override_defaults_oo`, C would call that method by the same name, so you now get an error. Give the method a different name.

## Fix calling a generic `apply` on a type parameter

`Foo[U8](1)` creates a `Foo` and calls its generic `apply` with the type argument `U8`, if `Foo` itself isn't generic. With a type parameter in place of `Foo`, that was an error:

```pony
trait Identity
  new val create()
  fun apply[X: Any val](x: X): X => x

class G[A: Identity val]
  fun f(): U8 => A[U8](1)
```

`ponyc` said that it "can't qualify a type parameter with type arguments". This compiles now.

## Fix `is` for tuples with different structs or pointers

If a tuple was in a union, `is` and `isnt` compared the structs and pointers in it only by address. Pointers of different types at the same address were the same value, although comparing the two pointers on their own gives `false`:

```pony
type T is ((Pointer[U8] tag, U8) | (Pointer[U16] tag, U8))

actor Main
  new create(env: Env) =>
    let a: T = (Pointer[U8], 1)
    let b: T = (Pointer[U16], 1)
    env.out.print((a is b).string())
```

This printed `true`, and prints `false` now. The same goes for a struct and another struct that's embedded at its start, and for a pointer and the object that it points to.

`is` could also give `false` for one struct compared with itself, if its type has a recursive type alias in its type arguments. It gives `true` now.

## Fix pony-lsp ranges of methods that end with a lambda or an object literal

If a method ended with a lambda or an object literal, its range in pony-lsp ended where the literal started. If your cursor was in the literal, the outline of your editor didn't show the method, and if you folded the method, most of the literal stayed. Now the range of the method includes the literal.

If you expanded the selection in a lambda, a lambda type or an object literal, the next step after it was the whole file. Now it's the code around it, then the method and then the type.

An `if`, a `match` or another block in a lambda now has a fold, and so does a constructor of an object literal.

## Reject more uses of expressions that have no value

Some expressions have no value. `_` is one, and so is an assignment to something that has no old value, such as `let x: U8 = 1`. `ponyc` already rejected most uses of them. It rejects three more kinds now.

### `_` on its own

`_` only means something where a value goes into it. These did nothing, and each of them is an error now, as `let _: U32` already was:

```pony
actor Main
  new create(env: Env) =>
    _
    let _
    var _
    var _: U32
```

That includes a branch, such as `if x then foo() else _ end`, and `break _`. Leave it out, or write `None`. You can still assign to `_`, with or without a declaration, and use it in patterns, in `for` loops, and for lambda parameters and captures.

### The body of a `recover`

The body of a `recover` is always used, even if you don't use the `recover` itself. These are errors now:

```pony
actor Main
  new create(env: Env) =>
    recover let x: U8 = 1 end
    recover _ = U8(1) end
    None
```

A body that has a value now gets the checks of a value that you use, too. If a method with a `ref` receiver returns a mutable object, you can't call it on an `iso` in a `recover`, because the object could be part of the `iso`:

```pony
class C
  fun ref child(): C => C

actor Main
  new create(env: Env) =>
    let c: C iso = C
    recover c.child() end
```

Without the `recover`, `c.child()` compiles, because nothing uses the result. The branches of an `if` in a `recover` also need types that can be in one union.

### A number next to a branch without a value

A number without a type takes its type from the other branches. A branch without a value has no type to give, so this is an error now:

```pony
actor Main
  new create(env: Env) =>
    let cond = env.args.size() > 1
    if cond then let x: U8 = 1 else 2 end
    None
```

`ponyc` already rejected it with `_ = U8(1)` in place of `let x: U8 = 1`. It's also an error with the first assignment to a `var` or a field, and with an assignment to something that you've consumed. Leave the number out, write `None` in its place, or give it a type, such as `U8(2)`.

## Fix rejected `iftype` specializations on type parameters with a capability set or no constraint

You couldn't write an `iftype` specialization of a method that has a type parameter with a capability set in its constraint, such as `#read` or `#any`:

```pony
class Reader
  fun size[A: Any #read](a: A): USize => 0
  fun size[A: Any #read](a: A): USize iftype A <: String val => a.size()
```

`ponyc` said that the "specialization type parameter constraint does not match the default", even though the two are the same. This compiles now.

A type parameter with no constraint worked, until a guard compared it with another type parameter. A later specialization was then "unreachable", even if it wasn't:

```pony
class Pair
  fun f[A, B](): U8 => 0
  fun f[A, B](): U8 iftype B <: A => 1
  fun f[A, B](): U8 iftype A <: U8 and B <: U16 => 2
```

`Pair.f[U8, U16]()` runs the last one now.

If a type parameter has no constraint in the method without a guard, it can't have one in a specialization either. `ponyc` accepted some of those before, and it could crash on them. Move the constraint into the guard instead. For `fun f[A: U8](): U8 iftype A <: U8`, write `fun f[A](): U8 iftype A <: U8`.

The same goes for two constraints that only look the same to a value, such as `Any tag` and `(Foo iso | Any tag)`. `ponyc` accepted a specialization with one of those in place of the other, and the specialization could then hand out two `iso` references to one object. Give both methods the same constraint. That includes a class that overrides the method without a guard, and inherits its specializations from a trait.

## Fix false errors for code that runs before a field's `consume`

An assignment can consume a field and assign it again, as in `f = g(consume f)`. Code that runs after the `consume` can't use the field, or call a method that could use it, until the assignment writes the field. `ponyc` applied these rules to the whole right side of the assignment. So it rejected these kinds of code, or crashed: code that runs before the `consume`, code on a path that doesn't run the `consume`, and code in a clause that can't run. These programs now compile:

```pony
class iso C
  fun box m(): USize => 0

primitive Take
  fun apply(n: USize, c: C iso): C iso^ => consume c
  fun one(c: C iso): C iso^ => consume c
  fun drop(c: C iso) => None

interface Sized
  fun size(): USize

class Holder
  var f: C iso = recover C end

  fun box peek(): USize => digestof f

  fun ref before(s: Sized) =>
    f = Take(digestof f, consume f)
    f = Take(f.m(), consume f)
    f = Take(peek(), consume f)
    f = Take(s.size(), consume f)

  fun ref either(b: Bool) =>
    f = if b then Take.one(consume f) else Take.one(consume f) end

  fun ref unused_condition() =>
    f = (
      Take.drop(consume f)
      repeat break until peek() == 0 end
      recover C end)
```

The body of the loop in `unused_condition` always leaves the loop, so its `until` condition can't run.

`ponyc` also checked the default value of a parameter when the call passes a value of its own. The default doesn't run then, so it no longer causes an error or a crash.

The type arguments can exclude a branch of an `iftype`. In a default value, or in a method that a type takes from a generic trait, code in that branch no longer causes an error or a crash. `ponyc` can tell that a branch is excluded if the type arguments leave no type parameter and no `this->` in the condition. There are two exceptions, both for a call that omits an argument: its receiver is a union, or a type parameter constrained by a union, an intersection, a trait or an interface, or the method has `iftype` specializations. For those calls, and for other conditions and methods, "Fix valid calls rejected after a field's `consume`" says which branches `ponyc` leaves out.

When a call on a union omits the argument, `ponyc` now checks the default of every type in the union. Before, it checked the default of only one of them, and the order of the types decided which one. The same goes for a type parameter whose constraint is a union. So this program, with `C` and `Take` as above, compiled. It is now an error, because the default in `Resets` writes a field that can be the consumed one:

```pony
primitive Reset
  fun apply(h: Holder): U8 => h.f = recover C end; 0

class Plain
  fun go(x: U8 = 0) => None

class Resets
  fun go(x: U8 = Reset(Holder)) => None

class Holder
  var f: C iso = recover C end

  fun ref call(d: (Plain | Resets)) =>
    f = (Take.drop(consume f); d.go(); recover C end)
```

To fix it, pass the argument:

```pony
  fun ref call(d: (Plain | Resets)) =>
    f = (Take.drop(consume f); d.go(0); recover C end)
```

The errors for code that uses the field after the `consume`, such as "can't assign to 'f' while it's consumed", now name the field in their Info line: "'f' is consumed here". Before, the line said "field consumed here". `ponyc` now reports each such place in the assignment. Before, it reported only the first one. For a call, it reports one error, at the call. It doesn't show every place in the called code.

## Fix pony-lsp using the wrong columns after a character that isn't ASCII

If a line had a character like `é` or `☺` in it, pony-lsp used the wrong columns for everything after it on that line. A rename changed the wrong code there, an error was marked too far to the right, and hover or go to definition could be about something other than what's at your cursor. Now the columns are right. Only an error far into a very long line, after more than 1,000 bytes, can still be marked too far to the right.

## Fix pony-lsp hover marking the wrong text

If you hovered over the `U32` in `U32(1)`, your editor marked `U32(1)`. For the `None` in `do None end`, it marked `None e`, and a longer name was only marked in part. The variable of a `with` and the parameter types of a lambda type had the same problem. Now it's the whole name and nothing else.

## Fix pony-lsp ranges that end in the wrong place

If you expanded the selection from `yy` in `k(1, yy)`, the next steps were `1` and then `k(1, yy` without the `)`. Now they're `1, yy` and `k(1, yy)`.

A method or a type that ended with a closing bracket or an `end` often didn't have it in its range, in the outline, go to definition, the call hierarchy and the type hierarchy. Other ranges had some of the text after them, such as `Array[U8] =` for the type of a field. Now a range ends where the code does.

## Fix compiler crash when a call infers its type argument and leaves out a `__loc` argument

`ponyc` crashed when it had to infer a call's type arguments and the call also left out an argument with the default `__loc`:

```pony
primitive Check
  fun apply[T: Stringable #read](value: T, loc: SourceLoc = __loc): String =>
    value.string() + " at line " + loc.line().string()

actor Main
  new create(env: Env) =>
    env.out.print(Check(env.args.size()))
```

Calls like this now compile, and the argument is the location of the call. If you worked around the crash by writing the type argument, as in `Check[USize](env.args.size())`, you no longer need to.

## Fix `addressof` passing C a function with the wrong signature

`addressof` in a generic method could give C a function whose parameter types or result type differ from the ones in the type parameter's constraint. In this program, `Named` declares that `label` takes a `U8`, so C passes a `U8`. But `Fixed` takes an `Any val`, so its function reads that number as the address of an object:

```pony
use @register[None](callback: Pointer[None] tag)

trait val Named
  fun @label(x: U8): U64

class val Fixed is Named
  fun @label(x: Any val): U64 =>
    match x
    | let n: U8 => n.u64()
    else
      0
    end

primitive Register
  fun apply[A: Named](a: A) =>
    @register(addressof a.label)

actor Main
  new create(env: Env) =>
    Register[Fixed](Fixed)
```

That's a compile error now. When `addressof` takes a method from a type parameter, the constraint has to name every type that the type argument can be, and the method must have the same parameter types and the same result type in each. A trait, an interface or `Any` isn't enough by itself. A class, a primitive or an actor is enough, and so is an intersection with one of them. For `addressof a.label`, where `a` is a value, a union of them is enough too, if their methods have the same signature. An `iftype` around the `addressof` can also narrow the type parameter to such a type. Some programs that worked are now errors, because the method happened to have the same signature in every type argument that they used.

To fix the error, assign the receiver to a variable whose type isn't a type parameter. C then gets a function with that type's signature:

```pony
// Before
fun apply[A: Named](a: A) =>
  @register(addressof a.label)

// After
fun apply[A: Named](a: A) =>
  let named: Named = a
  @register(addressof named.label)
```

If the constraint is a trait or an interface with a constructor, `addressof A.label` is an error too. Use a partial application instead: `A~label()`.

`addressof` of a method that has an `iftype` specialization is also an error now, if the type arguments can select a specialization with another result type. Give each specialization the same result type, or take the address of a function that calls the method. An intersection with another type that has the method, such as `(Special[A] & I2)`, still works.

`addressof` of a bare method on an intersection, such as `(I & J[B])`, could also give C a function with the wrong signature, and the program could crash. It happened when a type argument changed which member's method was used. C now gets a function with the signature that the compiler checked.

`addressof` of a method on a union, such as `(P[B] | Q[U8])`, had the same problem. The type arguments or the receiver's capability could change which `iftype` specialization was used. C now gets a function with the signature that the compiler checked there too.

## Fix pony-lsp and pony-lint ignoring some specialized methods

If a class specialized a method of a trait in another file, `pony-lsp` ignored the code of the version in the class:

```pony
// sized.pony
trait Sized[A]
  fun kind(): String => "any"
```

```pony
// main.pony
class Box2[A] is Sized[A]
  fun kind(): String iftype A <: U8 => Names.byte()

primitive Names
  fun byte(): String => "byte"
```

If you renamed `byte`, the call in `kind` kept the old name, and the program didn't compile anymore. If you renamed `kind` in the trait, the version in the class kept the old name. Find references, document highlight and incoming calls left out the code of the version in the class, and the class didn't fold completely.

It was the same if the class had the version without the `iftype`, and got the other one from the trait. Now all of this works for both versions.

`pony-lint` ignored these methods in its `safety/exhaustive-match` rule. It now checks them, so you can get new errors.

If you use the `pony_compiler` library, `AST.visit` now visits the versions of a specialized method that are written in the visited file, even if the `TK_METHODGROUP` with the versions has a position in another file. The visitor doesn't get such a group.

## Fix compiler crash on `this->` written in a bare lambda

A bare lambda has no receiver, so `this->` in it has nothing to refer to. When you wrote `this->` in the parameters, result or body of a bare lambda, `ponyc` could crash:

```pony
actor Main
  new create(env: Env) =>
    let size = @{(s: this->String ref): USize => s.size()}
    env.out.print(size("abc".clone()).string())
```

Now it's an error: "can't use 'this' for a viewpoint in a bare lambda". Write the type that the bare lambda takes, such as `String box`, in place of `this->String ref`. If you assign the bare lambda to something with a bare lambda type, use the same type there.

Some bare lambdas with `this->` compiled before, because the viewpoint didn't change the type or because the program never used the method they were in. They get the same error now. For example, `@{(s: this->String val): USize => s.size()}` needs to be `@{(s: String val): USize => s.size()}`.

In a `fun box` method, you can still use `this->` in a bare lambda type that isn't inside a bare lambda, such as `fun f(g: @{(this->String ref): USize})`. It refers to the receiver of that method. Inside a bare lambda, you can still use `this->` in a `fun box` method of an object literal. You can also use it in a regular lambda, if the bare lambda is in a `fun box` method. Both have a receiver.

## Report a `None` that can't be reached

`ponyc` gives an error for code after an expression that always jumps away, because it can never run. It missed that if the code was a `None` at the end of a method, a branch, a loop body or a sequence in parentheses:

```pony
actor Main
  new create(env: Env) =>
    env.out.print(f(true).string())

  fun f(c: Bool): (U8 | None) =>
    if c then return 1 else return 2 end
    None
```

This is an `unreachable code` error now, as it already was with a `U8(7)` in place of the `None`. Remove the `None`.

## Fix call that passed arguments to the wrong parameters on a union of equivalent types

Two interfaces can be subtypes of each other and still have different parameter names. `ponyc` kept only one of them in a union, and which one depended on their order. So the order of the union changed what a call did:

```pony
interface val WidthFirst
  fun area(width: U32, height: U32): U32

interface val HeightFirst
  fun area(height: U32, width: U32): U32

primitive P
  fun apply(x: (WidthFirst | HeightFirst)): U32 =>
    // Passed 2 as the first argument. With (HeightFirst | WidthFirst), passed 3.
    x.area(where width = 2, height = 3)
```

`ponyc` now keeps both types, and reports an error for this call in either order, because the types don't agree on which parameter is `width`. To fix the error, pass the arguments by position.

This applies to equivalent types: two types that are subtypes of each other but aren't the same type. Other examples are `Array[WidthFirst]` and `Array[HeightFirst]`, and a type parameter `A` and `Point` where `Point` is a class and `A: Point`. It applies wherever `ponyc` makes a union, including from a type in the program, from a type argument, and from the values of an `if`, a `match` or an array literal. It also applies to the intersection that an `iftype` such as `iftype A <: (WidthFirst & HeightFirst)` gives its value. A lambda or an array literal whose expected type is a union of equivalent types now gets its types from all of them. If it would get equivalent structs or bare lambda types, or tuples with those, they can't be combined, and a lambda has to write its types.

Two types that are only written differently, such as `Array[(U8 | None)]` and `Array[(None | U8)]`, are still one type.

The order can still matter in a few cases. A union that you write keeps only the first of two equivalent tuples, such as `(WidthFirst, U8)` and `(HeightFirst, U8)`. The value of an `if`, a `match` or an array literal with two equivalent tuples has the type of one of them if the tuples have elements that can't be in a union, such as an `S[WidthFirst]` and an `S[HeightFirst]` where `S` is a struct. And if `ponyc` infers a type argument from an intersection, such as `(Get[WidthFirst] & Get[HeightFirst])`, it uses the first type.

Some code that compiled before now gives an error, because the type of a value is a union of equivalent types:

- You can't read or assign a field of a union. Give the value one of the types first:

```pony
// Before
fun x_of[A: Point](a: A, p: Point): U32 =>
  (if a.is_valid() then a else p end).x

// After
fun x_of[A: Point](a: A, p: Point): U32 =>
  let point: Point = if a.is_valid() then a else p end
  point.x
```

- A condition has to be a `Bool`. Where `B: Bool`, the union of `B` and `Bool` isn't one:

```pony
// Before
fun either[B: Bool](first: Bool, a: B, b: Bool): U8 =>
  if (if first then a else b end) then 1 else 0 end

// After
fun either[B: Bool](first: Bool, a: B, b: Bool): U8 =>
  let c: Bool = if first then a else b end
  if c then 1 else 0 end
```

- You can't call a constructor through an alias for a union, or use a union as the type argument for a type parameter that needs a constructor. Use one of the types:

```pony
type Either[A: Point] is (A | Point)

// Before
fun make[A: Point](): Point => Either[A]

// After
fun make[A: Point](): Point => Point
```

- `ponyc` can't infer `T` for a parameter such as `a: Array[T]` when the argument is a union of `Array[WidthFirst]` and `Array[HeightFirst]`. Give the argument one of the types first, or write the type argument:

```pony
// Before
fun count(first: Bool, a: Array[WidthFirst], b: Array[HeightFirst]): USize =>
  size_of(if first then a else b end)

// After
fun count(first: Bool, a: Array[WidthFirst], b: Array[HeightFirst]): USize =>
  size_of[WidthFirst](if first then a else b end)
```

- A struct can't be a member of a union, so the branches of an `if` or a `match`, or the elements of an array literal, can't be equivalent structs. `Pointer` and `NullablePointer` are structs. For an `if` or a `match`, assign a value to a variable of the type you want first. For an array literal, write the type:

```pony
// Before
fun widths(first: Bool, a: Pointer[WidthFirst], b: Pointer[HeightFirst]) =>
  let one = if first then a else b end
  let both = [a; b]

// After
fun widths(first: Bool, a: Pointer[WidthFirst], b: Pointer[HeightFirst]) =>
  let c: Pointer[WidthFirst] = b
  let one = if first then a else c end
  let both = [as Pointer[WidthFirst]: a; b]
```

- An array literal also needs a type if its elements have equivalent bare lambda types:

```pony
// Before
fun calls(a: @{(WidthFirst): U8}, b: @{(HeightFirst): U8}) =>
  let both = [a; b]

// After
fun calls(a: @{(WidthFirst): U8}, b: @{(HeightFirst): U8}) =>
  let both = [as @{(WidthFirst): U8}: a; b]
```

- A lambda needs written types if the expected types give it equivalent structs or equivalent bare lambda types. This applies to its parameters and to its result, as in `{(): Pointer[WidthFirst] => Pointer[WidthFirst]}`:

```pony
interface val UseWidth
  fun apply(p: Pointer[WidthFirst]): Bool

interface val UseHeight
  fun apply(p: Pointer[HeightFirst]): Bool

// Before
let f: (UseWidth | UseHeight) = {(p) => p.is_null()}

// After
let f: (UseWidth | UseHeight) = {(p: Pointer[WidthFirst]) => p.is_null()}
```

- A number such as `7` needs one type. Where `A: U8`, `ponyc` can't choose between `A` and `U8`. This is also true for a number in an array literal or a lambda whose expected type has both, such as `(Array[A] | Array[U8])`:

```pony
// Before
fun pick[A: U8](n: U8, a: A, u: U8): String =>
  (match n | 0 => a | 1 => u else 7 end).string()

// After
fun pick[A: U8](n: U8, a: A, u: U8): String =>
  (match n | 0 => a | 1 => u else U8(7) end).string()
```

## Fix a lambda's `_` parameter hiding a variable outside the lambda

`ponyc` gave a lambda parameter written as `_` the name of the parameter in the expected type. That name then hid a variable with the same name outside the lambda. This printed 3 and now prints 11:

```pony
interface val Combine
  fun apply(b: U32, a: U32): U32

actor Main
  new create(env: Env) =>
    let b: U32 = 9
    let f: Combine = {(_, x) => b + x}
    env.out.print(f(1, 2).string())
```

If there is no `b` outside the lambda, using `b` in it is now an error. Name the parameter `b` instead:

```pony
// Before
let f: Combine = {(_, x) => b + x}

// After
let f: Combine = {(b, x) => b + x}
```

## Require an `iftype` specialization to use the default method's parameter names

An `iftype` specialization could name its parameters differently from the default method, the one without an `iftype`. In generic code, which of the two runs depends on the type argument, so `ponyc` matches named arguments against the default method. If the specialization ran, it could get those arguments in the wrong parameters:

```pony
class val Size[T: Any val]
  fun put(width: U32, height: U32): U32 =>
    (width * 10) + height
  fun put(height: U32, width: U32): U32 iftype T <: U8 =>
    (width * 10) + height

actor Main
  new create(env: Env) =>
    env.out.print(generic[U8](Size[U8]).string())

  fun generic[T: Any val](x: Size[T]): U32 =>
    x.put(where width = 1, height = 2)
```

This printed `21` instead of `12`. Now the specialization is an error: "specialization parameter name does not match the default".

The same rule applies when one of the two methods is inherited. For example, if `class Foo[A: Any val] is T[A]` inherits a specialization with the guard `iftype A <: U8` and has its own default method, that method has to use the specialization's parameter names. `class Foo is T[U8]` can use other names, because its method replaces the specialization.

To fix the error, give the parameters the same names in the same order. Before:

```pony
class val Size[T: Any val]
  fun put(width: U32, height: U32): U32 =>
    (width * 10) + height
  fun put(w: U32, h: U32): U32 iftype T <: U8 =>
    (w * 10) + h
```

After:

```pony
class val Size[T: Any val]
  fun put(width: U32, height: U32): U32 =>
    (width * 10) + height
  fun put(width: U32, height: U32): U32 iftype T <: U8 =>
    (width * 10) + height
```

## Fix wrong numbers passed to C after `...`

An `F32` that you passed after `...` in an FFI call reached C as a different number. On x86-64 Linux, this example printed `0.000000` instead of `1.500000`:

```pony
use @printf[I32](format: Pointer[U8] tag, ...)

actor Main
  new create(env: Env) =>
    @printf("%f\n".cstring(), F32(1.5))
```

C reads a `double` there and never a `float`, so `ponyc` now converts an `F32` after `...` to a `double`. This was wrong on every platform except macOS on Arm.

If a C function isn't variadic and takes a `float`, but you declare it with `...`, declare the parameter now. Passing an `F32` to it worked on some platforms, and now the C function gets a wrong number:

```pony
// For the C function `float scale(float x)`.

// Before
use @scale[F32](...)

// After
use @scale[F32](x: F32)
```

## Fix valid object literals rejected when they use an outer variable or field

The field initialisers of an object literal can use variables from outside the literal. The compiler rejected some literals that do this correctly.

The first is a literal in the body of a lambda or in a method of another object literal. Its field initialisers couldn't read a variable from outside both, and the error was `can't find declaration of 'n'`:

```pony
actor Main
  new create(env: Env) =>
    let n: U64 = 3
    let outer = object
      fun inner(): Any ref =>
        object
          let m: U64 = n
        end
    end
```

The second is an object literal with a behaviour, which is an actor, with an initialiser that consumes a field of an `iso` or `trn` object. The error was `consuming a field is only allowed if it is reassigned in the same expression`, although the field gets a new value in the assignment around the literal:

```pony
class Keys
  var data: Array[U8] ref = [1]

primitive Fresh
  fun apply(old: Any tag): Array[U8] iso^ => recover [2] end

actor Main
  new create(env: Env) =>
    let k: Keys iso = recover Keys end
    k.data = Fresh(object
      let old: Array[U8] tag = consume k.data
      be go() => None
    end)
```

The consumed value still has to be sendable. A `ref` field of an `iso` object is consumed as a `tag`, so it is. A `ref` field of a `trn` object is consumed as a `box`, so it isn't.

The third is an object literal with an overloaded method. When a method written between the overloads had a lambda that captured a variable by name, and the later overload used that variable too, the error was `declaration of 'n' appears after use`:

```pony
actor Main
  new create(env: Env) =>
    let n: U64 = 3
    let counter = object
      fun f[B: Any val](x: B): U64 => 1
      fun k(): U64 => {()(n): U64 => n}()
      fun f[B: Any val](x: B): U64 iftype B <: U64 => n
    end
```

All three now compile.

## Show the call in errors for the use of a consumed field

An assignment can consume a `var` field and give it a new value. Until the field has its new value, code that can use it is an error, and so is a call of a method that can use it. For such a call, `ponyc` reported the error inside the called method and didn't show the call. That method can be correct code, and two wrong calls of it in one assignment gave only one error. The error is now at the call. An Info line shows the place in the called code.

```pony
class Data

class Holder
  var data: Data iso = recover Data end

  fun ref clear() => data = recover Data end

  fun ref replace() =>
    data = (send(consume data); clear(); recover Data end)

  fun send(d: Data iso) => None
```

Before:

```
main.pony:6:22: Cannot reference consumed field or a field of the same type after consume or in any function called.
  fun ref clear() => data = recover Data end
                     ^
    Info:
    main.pony:9:18: field consumed here
        data = (send(consume data); clear(); recover Data end)
                     ^
```

Now:

```
main.pony:9:33: can't call 'clear' while 'data' is consumed
    data = (send(consume data); clear(); recover Data end)
                                ^
    Info:
    main.pony:6:22: this uses field 'data', which the compiler can't tell apart from the consumed field
      fun ref clear() => data = recover Data end
                         ^
    main.pony:9:18: 'data' is consumed here
        data = (send(consume data); clear(); recover Data end)
                     ^
```

A call gets one error, even if it uses more than one consumed field. The Info lines can show only some of the fields: another one shows after you fix the first. A `for` loop gets one error for each of its iterators that can use the field: "can't iterate here while 'data' is consumed".

These errors in the assignment itself have new texts too, which name the fields and methods:

- A write to the consumed field: "can't assign to 'data' while it's consumed".
- The use of a field that can be the consumed one, such as the same field of another object: "can't use 'other.data' while 'data' is consumed, because the compiler can't tell them apart".
- A write to, or a consume of, something that the consumed field is reached through: "can't assign to 'holder' while 'holder.data' is consumed, because 'holder.data' can be reached through it".
- A call through an interface or a trait: "can't call 'apply' while 'data' is consumed, because the compiler can't tell which method runs".

A read of the consumed field itself still gets "can't use a consumed local or field in an expression".

This change doesn't affect which programs compile.

## Fix programs crashing at startup on OpenBSD on recent CPUs

On x86-64 OpenBSD, a program could stop with an illegal instruction error, usually before it ran any Pony code. It happened on CPUs that have Intel's indirect branch tracking, to two kinds of program:

- Programs with a C file in one of their packages. With `--static`, only the ones in which C code calls a function in that file through a pointer, such as a comparison function for `qsort`.
- Most programs that you compiled with `--thin-lto`.

OpenBSD turns this CPU feature on for each program, so all of a program's code has to be made for it. `ponyc` now does that for Pony code and for C files.

## Report more partial functions that can't raise an error

`ponyc` gives an error for a function marked with `?` if the only thing in it that could raise an error is a call to itself, because then nothing ever does. It missed that if every path through the function ends in a jump, such as a `return`, or if the function calls a method on the result of the call to itself:

```pony
primitive P
  fun f(c: Bool): U8 ? =>
    if c then return f(c)? else return 1 end

  fun g(c: Bool): U8 ? =>
    if c then g(c)? + 1 else 1 end
```

These compiled before, and now you get "function signature is marked as partial but the function body cannot raise an error". To fix it, remove the `?` from the function and from its calls, and any `try` that then has nothing to catch:

```pony
primitive P
  fun f(c: Bool): U8 =>
    if c then return f(c) else return 1 end

  fun g(c: Bool): U8 =>
    if c then g(c) + 1 else 1 end
```

## Fix captures that lost the alias of a type parameter

A lambda, an object literal or a partial application couldn't capture a value whose type is the alias of a type parameter, such as `X!`. The capture was given the type `X`, and the value's `X!` doesn't fit in an `X`:

```pony
primitive P
  fun f[X](x: X!) => {()(x) => None}()
```

```
argument not assignable to parameter
    argument type is X #any !
    parameter type requires X #any ^
```

Capturing an `x: X` by name failed the same way, because the capture is an alias of `x`. So did an `X!` inside a union, a tuple or a type argument, as in `Array[X!]`, and a bound argument of a partial application:

```pony
class C
  fun g[X: Any #any](x: X!) => None

primitive P
  fun f[X: Any #any](c: C, x: X!) => (c~g[X](x))()
```

These now compile, and the capture keeps the `!`.

Some programs that compiled because of this bug are now errors. The compiler ignored a `!` or `^` that was written on a type parameter in a capture's type, and now it counts.

A capture declared as `X!` is an alias, so it can't be used as an `X`:

```pony
class K
  var n: U64 = 0
  fun ref inc() => n = n + 1

primitive P
  fun f[X: K iso](x: X) => {ref ()(y: X! = consume x) => y.inc()}()
```

Declare the capture as `y: X` instead. In the same way, an `Array[X]` can't be captured as an `Array[X!]` or an `Array[X^]`.

A capture can't be declared as `X^` when `X` can be `iso` or `trn`, on its own or as a member of a union or tuple. A local variable or a field can't have such a type, and the compiler already rejected a capture declared as `String iso^`. Remove the `^` from the capture:

```pony
// Before
{()(y: X^ = consume x) => None}

// After
{()(y: X = consume x) => None}
```

An object literal with a behaviour can't use a parameter declared as `X^`, or as a type alias for it, as an `X` in one field initialiser and then consume it in another. That gave the same `iso` to both:

```pony
primitive P
  fun f[X: Any #send](x: X^): Any tag =>
    object
      let a: X = x
      let b: Any tag = consume x
      be go() => None
    end
```

## Compile C shims with a stack protector on macOS and OpenBSD

`ponyc` now compiles the C files in a package with a stack protector on macOS and OpenBSD, as `clang` does on those systems. The compiler puts a check value after the arrays on a function's stack. If C code writes past the end of an array and changes that value, the program stops when the function returns. Before, it could continue with overwritten memory.

Correct C code does the same as before. Functions that have the check run a few more instructions. On macOS, arrays smaller than 8 bytes and some arrays in structs aren't checked.

## Reject `consume this` in constructors

A constructor returns the new object, so consuming `this` there doesn't give you anything: `this` is never `iso` or `trn` in a constructor, and you can use it without the `consume`. `ponyc` accepted it if nothing after it used `this`, but gave you an error for a `return` after it. Now it's always an error:

```pony
class Example
  new create() =>
    let self: Example ref = consume this
```

Remove the `consume`:

```pony
class Example
  new create() =>
    let self: Example ref = this
```

## Fix `this` being a `tag` in a `repeat` condition that can't run

If every path through the body of a `repeat` loop leaves the loop, nothing runs its `until` condition. In a constructor or the initial value of a field, `ponyc` still treated `this` as a `tag` there if some field didn't have a value yet, and rejected valid programs like this one:

```pony
class Example
  var _x: U8

  new create() =>
    repeat
      break
    until this.ready() end
    _x = 1

  fun ref ready(): Bool => true
```

It compiles now.

## Reject tuples after `...` in FFI calls

`ponyc` gives an error if you pass a tuple to a C function, because C doesn't take a Pony tuple as an argument. It didn't do that for an argument after `...`. The program compiled, and C could read the wrong values. This printed `7 0.000000`:

```pony
use @printf[I32](format: Pointer[U8] tag, ...)

actor Main
  new create(env: Env) =>
    let t: (I32, F32) = (7, 1.5)
    @printf("%d %f\n".cstring(), t)
```

It's an error now. In generic code, you get it if the type argument is a tuple. Some of these calls worked by luck, and they are errors too. Pass each element instead:

```pony
    @printf("%d %f\n".cstring(), t._1, t._2)
```

The compiler also crashed if a type argument made a tuple the result of an FFI call. That's an error now.

## Reject `iso` and `trn` values in `with` blocks

A `with` block calls `dispose()` on its variables, no matter how you leave the block, so they can't be `iso` or `trn`. `ponyc` didn't check that. It gave you a `tag` in place of an `iso` and a `box` in place of a `trn`. Now it's an error.

A class without a constructor gets one that is `iso`, so this compiled before and is an error now:

```pony
class Resource
  fun dispose() => None

actor Main
  new create(env: Env) =>
    with r = Resource do
      None
    end
```

If the class is yours, give it a constructor that isn't `iso` or `trn`:

```pony
class Resource
  new create() => None
  fun dispose() => None
```

If it isn't, turn the value into a `ref` or a `val` before the `with`:

```pony
actor Main
  new create(env: Env) =>
    let resource: Resource ref = Resource
    with r = resource do
      None
    end
```

The same goes for a type parameter that can be `iso` or `trn`.

If the value of an assignment or the initialiser of a `with` has an error, `ponyc` no longer adds "cannot infer type of" errors for the new variables on its left side.

## Fix false compile errors on deeply nested types

`ponyc` could reject a valid program that used a generic type nested five or more levels deep, such as this one:

```pony
actor Main
  new create(env: Env) =>
    let a = Array[Array[Array[Array[Array[U8]]]]]
    env.out.print(a.size().string())
```

This failed with "right side must be a subtype of left side". It compiles now.

The same could happen with type aliases that refer to each other, when one was nested inside a type argument:

```pony
type E0 is (None | Array[E0] | Array[E1])
type E1 is (U8 | Array[E1] | Array[E2])
type E2 is (U16 | Array[E2] | Array[E3])
type E3 is (U32 | Array[E3] | Array[E0])

class G[T]

actor Main
  new create(env: Env) =>
    let g = G[Array[Array[E0]]]
```

This failed with "type argument is outside its constraint". It compiles now too.

## Compile C shims with more of the platform's defaults

When `ponyc` compiled the C files in a package, it left out some options that the `clang` command uses. It now uses these:

- **All platforms:** release builds use vector instructions for loops where they can, which makes many loops over arrays faster.
- **All platforms:** if the CPU you build for has an instruction for it, C code can compute `a * b + c` in one step. 64-bit Arm CPUs and most recent x86-64 CPUs have one. `ponyc` builds for your computer's CPU unless you use `--cpu` or `--triple`. The instruction is faster and rounds once instead of twice, so the last digit of a floating-point result can change. To turn this off in a C file, add `#pragma STDC FP_CONTRACT OFF`.
- **macOS:** C code no longer assumes that memory is aligned to more than 16 bytes, unless a type has its own `aligned` attribute. `malloc` doesn't guarantee more.
- **OpenBSD:** C code can use a thread-local variable from a library that the system's compiler built. Before, the program didn't link.

## Fix compiler crash when calling a bare method on an intersection

Generic code could crash the compiler when it called a bare method on an intersection type whose members have different signatures for that method:

```pony
interface A
  fun @m(a: (U32 | None)): (U32 | None)

interface B
  fun @m(a: U32): U32

class Both
  new create() => None
  fun @m(a: (U32 | None)): U32 => 8

primitive Go
  fun apply[X: B ref](x: X): U32 => x.m(7)

actor Main
  new create(env: Env) =>
    let x: (A & B) = Both
    env.out.print(Go[(A & B)](x).string())
```

This now compiles and prints `8`. When both signatures took tuples, such as `(U32, String)` and `(U32, Array[U8] val)`, the program could compile and give the method a tuple with the wrong type, so a `match` on it took the wrong branch. That works now. The compiler could also crash on a call if one member's method was bare and the other's wasn't. That compiles now. No object can have both methods, so the call never runs.

`ponyc` also rejected some valid calls. If only the second member's bare method could take the type arguments written in a call, the call was an error. So was `addressof` with those type arguments, and so was a partial application with them on a type parameter whose constraint has a constructor. A call on a union such as `((A & B) | C)` was an error too when only `B`'s method was compatible with `C`'s. These now compile. When the compiler infers all the type arguments, or uses the defaults for all of them, it still checks only one of the methods, so the call is an error if that method can't take them.

## Fix rejected calls on unions in generic code

Calling a method on a union in generic code could fail to compile when no single member's method could stand in for all the others:

```pony
class CA
  new create() => None
  fun m(a: (U32 | None)): (U32 | None) => a

class CB
  new create() => None
  fun m(a: (U32 | String)): (U32 | String) => a

interface W
  fun m(a: U32): (U32 | None | String)

primitive P
  fun apply[X: W box](x: X): (U32 | None | String) => x.m(7)

actor Main
  new create(env: Env) =>
    env.out.print(P[(CA box | CB box)](CA).string())
```

Both classes can take a `U32`, and `W` covers both results, so this is a valid program. `ponyc` still rejected it:

```
can't find a compatible 'm' method on type '(CA ref | CB ref)'
```

The program now compiles and prints `7`.

The same error could happen without generics, when the members of the union had different capabilities and one of the methods used `this->` in a parameter or result type. Those calls compile now too.

We also fixed a compiler crash on a `match` whose value pattern has an intersection of private types as its type.

## Fix missing inlay hints in pony-lsp

`pony-lsp` left out most inlay hints for code in an object literal or a lambda:

```pony
let outer = U32(1)
object is Runner
  fun run(x: U32): U32 =>
    let inner = x + outer
    inner
end
```

`outer` had the hint `: U32 val`, and `inner` had none. Now the variables, fields and methods in a literal have their hints, and so does a variable in the capture list of a lambda. The parameters and the return type of a lambda still have none.

Hints were also missing for some specialized methods, and for methods that are written between two versions of a specialized method. They have their hints now.

The variable in a `with` could have the same hint twice, and there could be a hint where an object literal or a lambda uses a variable from outside of it. Neither happens anymore.

## Fix pony-lsp ranges that end before the last of several joined strings

If a method ended with strings that are joined by a `+`, `pony-lsp` could end its range before the last one:

```pony
fun two(): String =>
  "a" +
    "b"
```

The outline ended `two` one line too early, and so did its fold and the steps of expand selection. They now end after `"b"`.

`pony-mutate` reported a mutation of such a string at the `+` only. It now includes the string after it, if that's on the same line. The end column of a string on several lines isn't past the end of its first line anymore.

If you use the `pony_compiler` library, `AST.end_pos` and `AST.span` now return the end of the last string for strings that the compiler joined. `AST.token_len` returns the number of bytes from the position of the joined string to that end.

## Fix valid specializations rejected when a type parameter is constrained by a narrowed one

`ponyc` rejected some types that provide a trait whose method has an `iftype` guard, with "type does not implement its provides list". It could happen when the type got the method through a second trait, and the constraint of one of the method's type parameters is a type parameter of the trait.

```pony
trait val Source[P: Any #any]
  fun convert[X: P](from: P): (X | None) => None
  fun convert[X: P](from: P): (X | None) iftype P <: U8 => None

trait val NamedSource[P: Any #any] is Source[P]

primitive Numbers[P: Any #any] is NamedSource[P]
```

`Numbers` has the methods that `NamedSource` asks for, because both get them from `Source`. This compiles now.

## Fix valid partial applications rejected when a method uses `this->`

When you bound an argument to a `this->` parameter such as `this->String ref` on a `ref` receiver, the partial application gave a lambda that needed a `ref` receiver. You couldn't use it where a `box` lambda is expected:

```pony
class C
  fun box m(x: this->String ref) => None

primitive P
  fun f(c: C, s: String ref) =>
    let g: {box (): None} ref = c~m(s)
    g()
```

```
right side must be a subtype of left side
    ref method is not a subtype of box method
```

This now compiles, as the lambda `{box ()(c, s): None => c.m(s)}` already did.

## Rename overriding methods in pony-lsp

If you renamed a method of a trait, the methods that override it kept the old name:

```pony
trait Named
  fun name(): String => "?"

class Dog is Named
  fun name(): String => "dog"
```

If you renamed `name` in `Named` to `title`, `Dog.name` didn't override it anymore. A call of `title` on a `Dog` then returned `?`. If the method in the trait had no body, the program didn't compile. It was the same if you started from `Dog.name`.

Rename now changes the method, the ones that override it, and the ones that it overrides. If a class gets a method from two traits, the methods of both are renamed.

If one of them is outside of your workspace, you get an error, and nothing is renamed. So you can't rename a `string` that overrides the one of `Stringable` anymore. It's the same if the compiler added one of the methods, such as a `create`.

A class that fits an interface doesn't have to name it in an `is`. Rename doesn't look for these classes. It also still leaves out some calls, such as `t.name()` if the type of `t` is a type parameter. The compiler reports them after the rename.

## Fix lambdas and object literals rejected when they use a field that every path has set

In a constructor, `ponyc` rejected a lambda or an object literal that used a field which a `match` had set, even when the `match` covered every case and each case set the field:

```pony
primitive Low
primitive High

class Limit
  let _value: U8
  let _show: {(): U8} val

  new create(level: (Low | High)) =>
    match level
    | Low => _value = 1
    | High => _value = 9
    end
    _show = {() => _value}

  fun show(): U8 => _show()

actor Main
  new create(env: Env) =>
    env.out.print(Limit(High).show().string())
```

This program failed with "can't use an undefined variable in an expression" at `_value` in the lambda. It now compiles and prints `9`. A case can also leave the constructor, with `error`, or with `return` after it sets the field. `ponyc` also no longer rejects a lambda or an object literal that uses a field with no value in the condition of a `repeat` loop whose body always leaves the loop, because nothing runs that condition.

A lambda or an object literal that captures a field which some path hasn't set is an error. When a lambda's body uses the field directly, or its capture list names the field without a value, as in `{()(_value) => _value}`, the error is now "can't capture field "_value" before it's initialized", as it is for an object literal's methods. Before, it was "can't use an undefined variable in an expression". A bare lambda can't capture anything, so there the error is now "can't find declaration of '_value'". When a lambda captures more than one such field, each one gets an error.

The compiler now reports this error after type checking, so `ponyc --pass=expr` and pony-lint no longer report it. When a program also has an error that the compiler finds earlier, such as a type error, the compiler reports that error and doesn't report this one until you fix it.

When the field is declared after the field initialiser that holds the lambda, the error is now "declaration of '_value' appears after use", as it is for an object literal.

## Give each package its own C headers for `\c_api\` types

C code that `ponyc` compiles calls the methods of a `\c_api\` type through a generated header. Until now, all the headers of a program went into the output directory. The header for a package was named after the `use`, and the one for the program after the program. Only the program's own package could call its own `\c_api\` methods from C. If a package used the program's package, or two packages had the same name, C code didn't compile or a call could run the wrong function.

Each package with C files now gets its own headers, and they have new names:

- `export.h` is for the package's own `\c_api\` types. The functions are called `Type_method`. This works in every package, not only in the program's.
- `p_name_export.h` is for a package that it uses. The functions are called `p_name_Type_method`. The name is the one in the `use`, or the last part of the path if there isn't one.

You have to change C files that include the old headers.

Before:

```c
// In the program `calculator`, which has: use math = "mathlib"
#include "calculator_export.h"
#include "math_export.h"

int64_t twice(int64_t x)
{
  return Calc_add(x, math_Adder_add(x, 0));
}
```

After:

```c
#include "export.h"
#include "p_math_export.h"

int64_t twice(int64_t x)
{
  return Calc_add(x, p_math_Adder_add(x, 0));
}
```

A C file only gets the headers for its own package and for the packages that its own package uses. If it included the header of a package that's only used somewhere else in the program, add a `use` for that package.

`ponyc` writes the new headers in a directory for each package, such as `calculator.main.c_api`, in the output directory. The output directory itself is no longer a place where C files find headers. If you build in your source directory, add `*.c_api/` to `.gitignore`. On Linux, macOS and the BSDs, `ponyc` stops with an error if such a directory belongs to another user who doesn't also own the output directory, for example after a build with `sudo`. Delete the directory and build again.

Delete old headers for packages, such as `math_export.h`, from your output directory. If it's also the directory of your C files, they can still include an old header, and the program then doesn't link.

A `#include` in a C file finds the new headers before any file in a `cincludedir:` directory. A header there with the same name used to hide the generated one. If you have your own `export.h` in one, and the package has `\c_api\` types, give your file a different name. A file in the same directory as the C file still comes first. If that's an `export.h`, use `#include <export.h>` to get the generated one.

`ponyc` reports an error if a C file includes a generated header, other than the program's own `export.h`, and also has another declaration of a function in it, or its own definition. C treats the two declarations as one function, so a call could run the method when you meant the other function, or the other way around. For example, if a package that the program uses has a `\c_api\` type `ERR` with a method `get_error`, a C file in that package can't include both `export.h` and an OpenSSL header that declares `ERR_get_error`. If the other declaration is meant to be the method, remove it. If it's a different function, give the method another name in C. For `export.h`, rename the type, the type alias or the method. For `p_name_export.h`, use the package by a different name. With `p_name_export.h`, you can also keep the name and use the two functions in different C files.

For the program's own `export.h`, it's only an error if the other function is private to the C file, such as a `static` one. The methods in that header have the same names for the linker as in C, so don't give one the name of a function in a C library that the program uses. If you write a library and only build it as a program, such as to run its tests, its `export.h` is the program's own. `ponyc` then allows another declaration of a function in it, but reports it when another program uses the library.

If a package uses the program's package, a C file in it can include the program's header, such as `p_app_export.h`. That file can't also have a private function or variable, such as a `static` one or an `inline` function, with the name that the method has in the program. For `p_app_Lib_get`, that's `Lib_get`. A call to the method could run the private function instead.

### C code that `ponyc` doesn't compile

The program's own `\c_api\` types still have a header in the output directory that's named after the program, such as `calculator_export.h`, and the names in it are the same as before. Only these functions have names that other C code can use. For a type in another package, `ponyc` no longer writes a header in the output directory. Add a `\c_api\` type alias in the program's package instead:

```pony
use math = "mathlib"

type \c_api\ Adder is math.Adder
```

The other C code then includes `calculator_export.h` and calls `Adder_add` instead of `math_Adder_add`.

## Fix valid values and calls rejected for a type parameter with a union constraint

When the constraint of a type parameter is a union of classes, primitives or actors, you can now use a value as that type parameter if it fits every type in the union. A new `C` fits both `C val` and `C iso`, but `ponyc` rejected this with "function body isn't the result type":

```pony
class C

primitive P[A: (C val | C iso)]
  fun f(): A => C

actor Main
  new create(env: Env) => P[C val].f()
```

That includes a type parameter that you narrow with an `iftype`:

```pony
class C

primitive P[A: C #any]
  fun f(c: C ref): String =>
    iftype A <: (C ref | C box) then
      let a: A = c
      "yes"
    else
      "no"
    end

actor Main
  new create(env: Env) => env.out.print(P[C box].f(C))
```

You can also call a `fun box` method when each type in the union is `trn`, `ref`, `val` or `box`. `ponyc` rejected the call to `g` here with "receiver type is not a subtype of target type":

```pony
class C
  fun box g(): U8 => 1

primitive P[A: (C trn | C val)]
  fun f(x: A): U8 => x.g()

actor Main
  new create(env: Env) => env.out.print(P[C val].f(C).string())
```

If the union has a `trn`, you can't call a `fun box` method on an `A` that you read from a field in a `fun box`, `fun val` or `fun trn` method. That includes the methods of a lambda or an object literal that captures the `A`. If every type in the union fits `C box`, assign the `A` to a `C box` first and call the method on that.

Because a value that fits every type in the union is now a subtype of the type parameter, some code that compiled before is an error:

- In a `match` on the value, a case for the type parameter always matches. An `else` or a later case after it can never run, and `ponyc` rejects it. Remove it.
- `as` can't convert the value to the type parameter. Use the value directly.

Before:

```pony
class C

primitive P[A: (C val | C iso)]
  fun f(c: C iso): String =>
    match consume c
    | let a: A => "matched"
    else
      "never"
    end

  fun g(c: C iso): A ? =>
    (consume c) as A
```

After:

```pony
class C

primitive P[A: (C val | C iso)]
  fun f(c: C iso): String =>
    match consume c
    | let a: A => "matched"
    end

  fun g(c: C iso): A =>
    consume c
```

## Fix wrong memory access with a union that repeats a number type

A program could read or write the wrong memory if it used an array of numbers as an array of a union in which every member is that number type. This printed a number that looks like part of an address, instead of `5`:

```pony
actor Main
  new create(env: Env) =>
    let a = Array[U64]
    let b: Array[(U64 | U64)] = a
    b.push(5)
    try env.out.print(a(0)?.string()) end
```

The same happened if the union used an alias for the type, as in `(U64 | Word)` with `type Word is U64`, or the type with another capability, as in `(U64 | U64 box)`. It also happened with other generic classes, such as a `Box[(U64 | U64)]` used as a `Box[U64]`. Some of these programs crashed.

`ponyc` also rejected some bare lambdas with a union like that in their type. They compile now.

A `match` on the result of a bare method, called on an intersection in generic code, could also skip a case that fits the value. Whether it did depended on the argument of the call.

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

## Report an error when a C function has the same name as a `\c_api\` method

In C, the method `f` of a `\c_api\` type `Lib` in your program's package is `Lib_f`. If a package in the program also declared a C function with that name, with `use @`, `ponyc` didn't report it. C code that called the method could get the C function instead, a package that called the C function could get the method instead, or the program didn't link.

It's now an error to have both. It's an error whichever package has the `use @`, even if nothing calls the C function or the `use @` has a condition like `if windows`. So this also rejects some programs that worked.

Before, if this program linked a C library that has `SSL_pending`, C code that called `SSL_pending` to run the method ran the library's function instead:

```pony
use @SSL_pending[I32](ssl: Pointer[None])

primitive \c_api\ SSL
  fun pending(x: I64): I64 => x + 1

actor Main
  new create(env: Env) =>
    env.out.print(@SSL_pending(Pointer[None]).string())
```

Give the type another name in C. A type alias does that without changing any Pony code that uses the type. C code then calls `Connection_pending`:

```pony
use @SSL_pending[I32](ssl: Pointer[None])

type \c_api\ Connection is SSL

primitive SSL
  fun pending(x: I64): I64 => x + 1

actor Main
  new create(env: Env) =>
    env.out.print(@SSL_pending(Pointer[None]).string())
```

You can get this error for a C function that you don't use yourself. The `net` package declares `ERR_get_error`, for example, so a program that uses `net` can't have a `\c_api\` type `ERR` with a method `get_error`.

If you write a library, you can get it when you build the library as a program, such as to run its tests, even though programs that use the library compile. A `use @Lib_f` only clashes with a `\c_api\` type `Lib` in the program's own package.

A package could also declare one of the program's methods with `use @` and call it through C. That's an error too. Call the method from Pony instead. Here, `Lib` is in the program's package, in the directory `program`, and `Caller` is in another package.

Before:

```pony
use @Lib_f[I64](x: I64)

primitive Caller
  fun apply(): I64 => @Lib_f(1)
```

After:

```pony
use "../program"

primitive Caller
  fun apply(): I64 => Lib.f(1)
```

## Add an `AST` method for the `^` and `!` on a whole viewpoint type

`AST` in the `pony_compiler` library has a new `fun box` method, `viewpoint_modifiers(): Array[String] val`. It returns the modifiers that apply to a viewpoint type as a whole, in the order they apply. A modifier is `^`, `!`, or the word `unaliased`, which does the opposite of `!`. You can't write a modifier on a whole viewpoint in Pony source, but an inherited method can have one in its types. Here, the type of `x` in `Holder.alias` is `(A->B)!`, and `viewpoint_modifiers()` returns `["!"]` for it:

```pony
trait Viewer[V: Any #any]
  fun alias(x: V!) => None

class Holder[A: Any trn, B: Any trn] is Viewer[A->B]
```

A tool that builds the text of a type from its nodes can add them like this:

```pony
use "pony_compiler"

primitive WithModifiers
  fun apply(viewpoint: AST box, text: String): String =>
    var result = text
    for modifier in viewpoint.viewpoint_modifiers().values() do
      let space = if modifier == "unaliased" then " " else "" end
      result = "(" + result + ")" + space + modifier
    end
    result
```

## Fix valid programs rejected because of a `repeat` condition that can't run

When the body of a `repeat` loop always leaves the loop, its `until` condition never runs. `ponyc` still applied two rules to the code in such a condition, and rejected valid programs because of it.

The first rule is about a method that you call while a field is consumed. That method can't use the field. Here, `helper` never does, because the loop always returns before its condition:

```pony
class Box
  var f: String iso = recover String end

  fun ref helper(s: String iso): String iso^ =>
    repeat
      return recover String end
    until
      f.size() == 0
    end

  fun ref update() =>
    f = helper(consume f)
```

Before, this failed with "Cannot reference consumed field or a field of the same type after consume or in any function called." Now it compiles.

The second rule is that `runtime_override_defaults`, and the methods it calls, can only call functions on primitives. Before, a call that breaks this rule got the error "the runtime_override_defaults method of the Main actor can only call functions on primitives", even in a condition that can't run. Now it compiles there.

## Fix slow type checking of values whose type comes from nested type aliases

`ponyc` could take a very long time to type check a function that used a union built from several levels of type aliases, when each level used the one below more than once:

```pony
trait val A
trait val B1
trait val C1
trait val B2
trait val C2

type P0 is A
type L1 is (P0 | B1)
type R1 is (P0 | C1)
type P1 is (L1 | R1)
type L2 is (P1 | B2)
type R2 is (P1 | C2)
type P2 is (L2 | R2)
// and so on, up to P20

primitive Example
  fun f(x: P20) =>
    let y = x
```

Each extra level nearly doubled the time to check a parameter with such a type, and a local whose type `ponyc` inferred from it. The same happened with intersections. The program above took 30 seconds to build with 20 levels, and it takes under 5 now. Other uses of these types can still be slow, for example a `match` on one, a method call on one, aliases that are nested in tuples, or, when the aliases are intersections, reading a field that has such a type.

Some error messages that print such a type are also shorter now. They print the members of a nested union directly in the outer union. If an alias to a union is used more than once, they print the members of that union once. The same applies to intersections. Take these aliases, where `A`, `B` and `C` are `trait val`s:

```pony
type P is (A | B)
type L is (P | C)
type R is (P | String)
```

An error about a parameter of type `(L | R)` printed `(((A val^ | B val^) | C val^) | ((A val^ | B val^) | String val^))`. It now prints `(A val^ | B val^ | C val^ | String val^)`.

## Fix `pony-agent-server` crash when inspecting an expression without a value

The `inspect` query of `pony-agent-server` stopped the server at some expressions that have no value, such as the `=` in `_ = foo()`:

```
src/libponyc/type/alias.c:871: sendable: Assertion `0` failed.
```

A `compile_intrinsic` in `builtin` did the same. The answer now has `"sendable": false` for these expressions, and the server goes on.

`CompileSession.is_sendable` in `pony_compiler` had the same problem. It returns `false` for the type of such an expression now.

## Fix valid uses of `this` rejected in constructors that set every field

In a constructor, `this` is a `tag` until every field has a value. The compiler could keep it a `tag` after every path through the code had set every field, such as after an exhaustive `match`, or after a `repeat` loop whose condition sets the last field:

```pony
primitive Red
primitive Blue

class Paint
  var code: U8

  new create(color: (Red | Blue)) =>
    match color
    | Red => code = 1
    | Blue => code = 2
    end
    mix()

  fun ref mix() => code = code + 1
```

This failed with "receiver type is not a subtype of target type". Now it compiles.

If your code depended on `this` being a `tag` in such a place, it can stop compiling, because the compiler now infers `ref` there. Here, `paints` used to be an `Array[Paint tag]`, which is what `Gallery.show` takes. Now it's an `Array[Paint ref]`, and the call is an error:

```pony
    match color
    | Red => code = 1
    | Blue => code = 2
    end
    let paints = [this]
    Gallery.show(paints)
```

To keep that type, write it:

```pony
    let paints: Array[Paint tag] = [this]
    Gallery.show(paints)
```

The reverse can happen after an `and` or `or` whose right operand sets the last field. That operand might not run, so `this` is a `tag` there, but the compiler could infer `ref`. In this constructor, both branches of the `if` used to have the type `(Paint ref, Paint ref)`. Now one is `(Paint tag, Paint ref)` and the other is `(Paint ref, Paint tag)`, and `._1` is an error, because a union of tuples has no elements:

```pony
  new mixed(flag: Bool, other: Paint) =>
    flag and (code = 1; true)
    let first: Paint tag = (if flag then (this, other) else (other, this) end)._1
    code = 2
```

Choose the element in each branch:

```pony
    let first: Paint tag = if flag then this else other end
```

One unusual kind of valid code can stop compiling. In it, the right operand of an `and` or `or` that isn't `Bool`'s sets the last field, in or after an argument that is or has an array literal, a lambda, a partial application, an `iftype`, or a control expression with bare lambda branches. The receiver of the same call has `this` as the value of an `if` or another control expression, in a tuple, as the operand of a `match`, as the receiver of a `.>` call to a `tag` method whose result is used, or to infer a type. Here `mask` is a `U8`, and `mix_all` is a `fun ref` that takes an array:

```pony
    (if flag then this else other end).mix_all([mask and (code = 1; U8(3))])
```

Set the field in an earlier statement:

```pony
    let m = mask and (code = 1; U8(3))
    (if flag then this else other end).mix_all([m])
```

## Fix compiler crash when an `iftype` condition rules out a type parameter's capability

ponyc could crash if an `iftype` condition was an intersection and you used a value of the type parameter in the branch:

```pony
trait T

class C is T
  fun box me(): this->C => this

primitive P
  fun f[A: C trn](a: A) =>
    iftype A <: (C box & T #read) then a.me() end
```

`A` is a `trn`, but `#read` is only `ref`, `val` or `box`. That left no capability for `a`, and ponyc crashed on the call. Other uses of `a`, such as `consume a` as an argument, gave an error like `A ^ is not a subtype of A trn ^`.

`a` is now a `trn` in the branch, as it is outside of it, and the call and the other uses above compile.

No type argument takes the branch above. The crash also happened in a branch that can run: with `iftype A! <: (C box & T #read)`, a `C trn` takes the branch, because an alias of a `trn` is a `box`.

A method guard had the same problem when the `#read` came from another type parameter. With `[A: C trn, Z: T #read]`, the guard `iftype A <: (C box & Z)` gave the error `specialization parameter type does not match the default`. It compiles now.

ponyc also rejected lambdas, object literals and partial applications in a branch or a guarded method like these, with the error `type parameter constraint has no valid capability`. They compile now, and an `A` in one is a `trn` too:

```pony
iftype A <: (C box & T #read) then
  let g = {(b: A!): A! => b}
  g(a).me()
end
```

That error is also gone for some other code under a condition like this: `A.create()`, `this` or a field in a class with the type parameter `A`, `let y: A = consume a` in a guarded method, and an `iftype` in the branch with a condition that names `A`, such as `iftype A! <: I[A] box`. With `[A: C #send]`, `a` is now a `val` under `iftype A <: (C box & T val)`, as it already was under `(T val & C box)`.

Some code in a branch like this compiled before and is an error now, as it is in any other branch. Two kinds were unsafe. You could return `consume a` as an `A^` when `a` was only an `A!`, which gave you a second `trn` to the same object. And a value of another type parameter could be used as a `val` when it was a `trn`, if that type parameter was narrowed to a union with `A`.

The others weren't unsafe, but you need to change them:

- An `as` that isn't needed, such as `a as C box`.
- A pattern that can never match, or that would need to check a capability at run time, such as `let b: C val`. It never matched before.
- An `else` on a `match` that covers every value.

```pony
// Before
match a | let b: C box => b.me() else None end

// After
match a | let b: C box => b.me() end
```

## Fix `pony-agent-server` exporting the types of object literals and lambdas

The compiler makes a type for each object literal, lambda and lambda type. The `exports` query of `pony-agent-server` listed these types with names such as `$1$0`, which you can't write in a program. They aren't in the list any more.

## Fix pony-lsp ranges of constructors and of fields with an initializer

If a type has fields with an initializer, pony-lsp got some ranges wrong:

- When you expanded the selection in a constructor, it skipped the constructor and grew to everything from the first field with an initializer to the end of the constructor. Now it grows to the constructor.
- When you expanded the selection in an initializer, it grew from the field to a range like that for each constructor. Now it grows from the field to all the members of the type.
- In the outline and in the search for symbols, a field ended after its type. Now it ends after the initializer.
- A block in an initializer, such as an `if`, could be folded once for each constructor. In a type without a constructor it couldn't be folded at all. Now it has one fold.

## Fix valid calls rejected after a field's `consume`

After you consume a field, and until you assign it again, you can't call a method that could use the field. `ponyc` didn't use the type arguments of the call when it looked for that, so it rejected valid programs or crashed. This program crashed it:

```pony
class iso K

primitive Sink
  fun apply(k: K iso) => None

primitive D
  fun f[A](c: C) =>
    iftype A <: String val then c.a = K end

class C
  var a: K iso = K

  fun ref run() =>
    a = (Sink(consume a); D.f[U8](this); K)
```

`D.f[U8]` never writes `a`, because `U8` isn't a `String`. Now it compiles.

`ponyc` also rejected a call of a generic method that calls a method on a value of its type parameter, if the type parameter's constraint is a trait or an interface. Now this is valid if the type argument is a class, an actor or a primitive. With `K`, `Sink` and `C` as above, this is valid:

```pony
interface val Named
  fun name(): String

class val Dog
  fun name(): String => "dog"

primitive Name
  fun apply[A: Named val](a: A): String => a.name()

class Owner
  var a: K iso = K

  fun ref run() =>
    a = (Sink(consume a); Name[Dog](Dog); K)
```

`ponyc` can't always tell that a branch of an `iftype`, or a specialization of a method, can't run. It can if the condition compares two different concrete types, such as `U8` and `String`. It can still give you an error if the condition is about a trait, an interface, an intersection, a capability or the type arguments of a type, if it compares a tuple with another kind of type, or if the type argument is a type parameter of the calling code. In a method's body, it doesn't always leave out the `else` of a condition that always holds. It also doesn't leave out the condition of a `repeat` loop whose body leaves the loop only for some type arguments.

## Stop exporting `\c_api\` methods that Pony can't call, and fix `this` in C calls to primitives

When C code called a `fun box` method of a `\c_api\` primitive, `this` was `box` in the method. When Pony code calls the method on the primitive itself, `this` is `val`. If the method used `this->`, the two calls could give different results:

```pony
primitive \c_api\ Example
  fun box check(): U8 => _is_val[this->String ref]()

  fun _is_val[A: String #read](): U8 =>
    iftype A <: String val then 1 else 2 end
```

`Example.check()` returned 1 in Pony, but `Example_check()` returned 2 in C. Now `this` is `val` in the C call too, and both return 1.

If a `fun box` method of a `\c_api\` primitive has specializations with `this->` in an `iftype` guard, C code now gets the specialization for `val`. If its signature is different from the one that C code got before, the function in the generated header is different too. A method that wasn't exported, because the old specialization was partial or had a tuple in its signature, can now be exported. One that was exported can now be missing, for the same reasons.

The types of a function in the header could also differ from the ones in the program, and C code then got a wrong value. This could happen if the program also used the exported type with type arguments that only differed in a `^`, such as `String iso^` instead of `String iso`, and the guard selected a different specialization for that. `ponyc` now reports an error when the types differ.

`ponyc` also exported methods with a receiver capability that a primitive or an actor never has in Pony code, unless the reference to it comes from an FFI call. It no longer exports the `fun iso`, `fun trn` and `fun ref` methods of a primitive, or the `fun iso`, `fun trn` and `fun val` methods of an actor. If a type has no other methods that C can call, `ponyc` now reports that it has no exportable methods.

If your C code calls one of these methods, change its capability. Use `fun box`, unless the method changes the fields of an actor. Then it has to be `fun ref`. If the body of an actor's `fun val` needs `this` or a field to be `val`, you have to change the body too.

Before:

```pony
actor \c_api\ Counter
  fun val limit(): U64 => 10
```

After:

```pony
actor \c_api\ Counter
  fun box limit(): U64 => 10
```

## Fix `pony-agent-server` leaving out private implementors in the trait's own package

The `implementors` query left out every private type, even those in the same package as the trait or interface. Now it lists those. It still leaves out the private types of other packages.

It also listed the types of object literals and lambdas in other packages, with names such as `$2$0`. Now it lists those only if they are in the same package as the trait or interface.

## Fix pony-lsp leaving out the field when you expand the selection in an object literal

If you expanded the selection from the initializer of a field in an object literal, it grew from the initializer to the whole literal. If you started at the name of the field, it grew to the field without its initializer. Now there's a step for the field, and it includes the initializer:

```pony
let o = object
  let k: U8 = if true then 1 else 2 end
  fun f(): U8 => k
end
```

From the `1`, the selection now grows to the `if`, to `let k: U8 = if true then 1 else 2 end`, and then to the literal.

These cases are fixed too:

- A named capture of a lambda, such as `x = y + 1` in `{()(x = y + 1) => x}`, didn't have a step.
- If an object literal or a lambda uses a variable from outside, the selection from the first use of the variable left out the expressions and the method around it.
- If you go to the definition of a field in an object literal or of a named capture, the range now includes the initializer.

## Improve the errors for a local used in its own initialiser and for tuples of fields that can't be assigned

When the initialiser of a local variable with a written type used that variable, the error only said that the variable was undefined. The error now names the variable and says that it's used inside its own initialiser. Take this program:

```pony
actor Main
  new create(env: Env) =>
    let x: U8 = x + 1
```

Before:

```
main.pony:3:17: can't use an undefined variable in an expression
    let x: U8 = x + 1
                ^
```

Now:

```
main.pony:3:17: can't use 'x' inside its own initialiser
    let x: U8 = x + 1
                ^
```

`ponyc` now also reports each field in a tuple of fields that you can't assign to. If `x` and `y` are `let` fields, `(p.x, p.y) = (1, 2)` used to give an error for `p.x` and nothing for `p.y`. Now both get an error.

## Fix pony-lsp ranges that end before the capability of a lambda

If a lambda has a capability after its `}`, such as `{() => None } val`, pony-lsp ended the lambda before the capability. A method, field or type that ends with the lambda ended there too. You could see that in the outline, in folds, and when you expanded the selection. If you started at the capability, the selection didn't expand at all. Now the lambda and everything that ends with it include the capability, and you can expand the selection from there.

## Fix numbers getting a type from an assignment that might not have a value

When you don't use the result of an `if`, a number in one branch can get its type from another branch. An assignment gives its old value, so an assignment to a `U8` variable gives the type `U8`. An assignment to a variable without a value has no old value and gives no type.

The compiler accepted some programs where the variable might not have a value:

```pony
actor Main
  new create(env: Env) =>
    let args = env.args.size()
    var x: U8

    if (args > 1) and (x = 1; true) then
      env.out.print("more than one")
    end

    // `x` has no value here when there is only one argument.
    if args > 2 then x = 2 else 3 end
    x = 4
```

The compiler now reports `Cannot infer type of unused literal` for the last `if`. The same is true after a `match` without an `else` that doesn't give the variable a value in every case, in the `then` clause of a `try` that a `return` can leave after the program consumes the variable, and for a field in a constructor. To fix the error, give the number a type, such as `U8(3)`, or remove it.

The compiler also rejected some programs where the variable or field always has a value, and it now accepts them:

```pony
actor Main
  new create(env: Env) =>
    let args = env.args.size()
    var x: U8

    repeat
      if args > 1 then
        x = 1
        continue
      else
        x = 2
        continue
      end
    until args > 0 else None end

    if args > 2 then x = 3 else 4 end
    env.out.print("done")
```

## Fix pony-lsp selection steps that end in the middle of an expression

When you expanded the selection, some steps ended in the middle of an expression, and others were missing:

- In a block without an `else`, such as `if n == 1 then x = n end`, the selection grew from `x` to `x =` and then to the whole `if`. Now it grows to `x = n` first.
- With an operator, there was a step such as `n +` before `n + 1`. With `x as U8`, there was a step `x as`.
- With `x(y)` and `x(y) = z`, there were steps such as `x(` and `(y) = z`.
- With several strings that are joined with `+`, there was a step such as `+ "b"`.
- With a method on a type, there was a step such as `Foo.` before `Foo.bar`.
- In an array literal, there was a step such as `[ n + 1` before `[ n + 1; n + 2 ]`.
- In a partial application, there were steps such as `foo(` and `this~foo(n`.
- In a `for` loop, there was a step that ended before the `do`, and one that ended before the `else`.
- From `object` or the `{` of a lambda, the first step was only that word or bracket. Now it's the whole literal.

If you go to the definition of a lambda's parameter that has no type, the range is only the parameter now. It could include the code after it.

## Make the C header for `\c_api\` types match the compiled functions

The C header that `ponyc` writes for a `\c_api\` type didn't always match the functions in the program.

The header said that a method that returns `None` is a `void` function in C, but the compiled function returned a pointer. It's now a `void` function too.

The header also declared `compile_intrinsic` methods, such as `linux` for a type alias of `Platform`. They have no function in the program, so C code that called one didn't link. They're no longer in the header.

Methods with a tuple in their signature aren't exported, but some methods with a union were exported when they shouldn't have been. That's a union where one member is a tuple, and all the others are subtypes of it with the same capabilities. For example, if a method takes `(A | (I2, U8))`, and `A` is `(I1, U8)`, where `I1` and `I2` are interfaces with the same methods, the union is one tuple type. The header had a `void*` for a union like that. If the members were the same type, the function took or returned the tuple itself. These methods are no longer exported.

Methods that take or return a bare lambda are no longer exported either. The header used `void*` for the bare lambda, but ISO C doesn't guarantee that a `void*` can hold a function pointer. If you have a method like that, put the function pointer in a C struct, pass a pointer to the struct as a `Pointer[None]`, and call the function from C.

Before:

```pony
primitive \c_api\ Numbers
  fun twice(f: @{(I64): I64}, x: I64): I64 => f(f(x))
```

```c
int64_t add_six(int64_t x)
{
  return Numbers_twice(add_three, x);
}
```

After:

```pony
use @call_function[I64](f: Pointer[None] tag, x: I64)

primitive \c_api\ Numbers
  fun twice(f: Pointer[None] tag, x: I64): I64 =>
    @call_function(f, @call_function(f, x))
```

```c
struct function
{
  int64_t (*call)(int64_t);
};

int64_t call_function(void* f, int64_t x)
{
  struct function* function = f;
  return function->call(x);
}

int64_t add_six(int64_t x)
{
  struct function f = {add_three};
  return Numbers_twice(&f, x);
}
```

If a type has no other methods that C can call, `ponyc` now reports that it has no exportable methods. This includes a type alias for a `NullablePointer`.

`ponyc` also reports an error for a method of a `\c_api\` type if the program uses the type with type arguments that only differ in a `^`, and C can't call the method in the same way for both. That happens if the `^` decides which specialization of the method is used. If you get this error, export a type of your own instead, with a method that has other types in its signature and calls the original method.

## Fix wrong matches and freed memory with types that differ only in a `^`

If a program used a generic type with `iso` and with `iso^` in its type arguments, such as `K[String iso]` and `K[String iso^]`, `ponyc` could lose track of which traits, interfaces and unions those types belong to. What went wrong depended on which one it saw first.

A `match` could skip an object that it should accept. This printed `none`, and prints `K` now:

```pony
class X

trait T[A]
  fun name(): String

class K[A] is T[A]
  fun name(): String => "K"

actor Main
  var k: K[X iso^] = K[X iso^]
  var other: (T[X iso] | None) = None

  new create(env: Env) =>
    let u: (T[X iso^] | None) = k
    match u
    | let t: T[X iso^] => env.out.print(t.name())
    | None => env.out.print("none")
    end
```

The garbage collector could also free what an object references while the program still used it. That happened if a field held the object as a trait in a union, such as `(T1 tag | T2[String iso^] box)`.

Not every case is fixed. The garbage collector can still free what an object in a tuple references. And if a field can hold a `K[String iso] tag` and a `K[String iso^] box`, it can't tell the two apart. It can free what the second one references, or crash because another actor changes the first one at the same time. A `match` can't tell them apart either, and accepts a `K[String iso^]` where the pattern is a `K[String iso]`, or a trait or interface of that type, such as `T[String iso]`. A `match` in a method that the program uses with both types can still go wrong too.

## Fix value patterns in inherited methods that take more values than they should

When a class inherits a method from a trait, a value pattern in that method, such as `this`, tested for the type that the `eq` of the class takes. That can be more than the `eq` of the trait takes, and the body of the method is only checked with the `eq` of the trait. This program printed `same`:

```pony
trait Same
  fun matches(x: (U8 | String)): String =>
    match x
    | this => "same"
    else
      "different"
    end

  fun eq(that: U8): Bool

class Anything is Same
  fun eq(that: (U8 | String)): Bool => true

actor Main
  new create(env: Env) =>
    env.out.print(Anything.matches("text"))
```

It prints `different` now. The `match` only calls `eq` with values that the `eq` of the trait takes, and any other value goes to the next case. That's the same as for a pattern whose type is a type parameter.

## Remove `AST.source`, `AST.module_data`, `SymStatus` and `SymStati` from `pony_compiler`

We removed four names from the `pony_compiler` library that gave you nothing that you could read:

- `AST.source` and `AST.module_data` returned handles to data that's private to the library. Use `AST.source_file` and `AST.source_contents` for the source of a node, and `Module` for the data of a module.
- `SymStatus` and `SymStati` were for the status of a symbol, and no public method returned one.

If you used `AST.source` to find out if a node has a source, use `AST.source_contents`.

Before:

```pony
if ast.source().is_none() then
```

After:

```pony
if ast.source_contents() is None then
```

## Fix slow compilation of calls on type parameters when type aliases repeat

A type alias can use another alias more than once, and that alias can do the same with the next one:

```pony
type X0 is (C ref | D ref)
type X1 is (X0 & (X0 | E ref))
type X2 is (X1 & (X1 | E ref))
// and so on

primitive P
  fun f[A: X2](x: A) => x.g()
```

The time to compile a method call on a type parameter with a constraint like that used to double with each alias. With `X22` as the constraint, one call could take about a minute. Now it takes a second or two. The same happened when the constraint of a type parameter named another type parameter more than once, as in `[A: I1 ref, B: (A & (I2 ref & A))]`, and that's fixed too. Some other code that uses types like these can still be slow to compile: a long list of type parameters that each name the one before more than once, a method call on a value whose type is such an alias and not a type parameter, some calls with named arguments, `==`, and partial application.

A call to a method that doesn't exist could print the same errors thousands of times when the constraint of each type parameter was a union of other type parameters. Now it prints far fewer.

## Fix `ponyc` missing some `iftype` guards that can never hold

`ponyc` never selects a method specialization whose guard no type can satisfy, and a type that inherits one doesn't have to give it a body. But `ponyc` missed a guard when the reason that it can't hold is how its type parameters depend on each other. In this program, `X` is an `Array[P] val`, so `P <: U8` and `X <: Array[String] val` can't both be true:

```pony
trait T[P: Any val]
  fun f[X: Array[P] val](): U8 => 0
  fun f[X: Array[P] val](): U8 iftype P <: U8 and X <: Array[String] val

class C[P: Any val] is T[P]

actor Main
  new create(env: Env) =>
    env.out.print(C[U16].f[Array[U16] val]().string())
```

`ponyc` rejected `C` with "no body found for method 'f'". Now it compiles the program, which prints `0`. `ponyc` also no longer reports an error for such a specialization when a type provides the trait twice, with different type arguments.

## Allow a viewpoint in the type of a `\c_api\` type alias

`ponyc` reported an error for a `\c_api\` type alias if its type had a viewpoint, even if that was a viewpoint of a single concrete type:

```pony
class Bar
  fun get(): I64 => 1

type \c_api\ Foo is val->Bar ref
```

```text
only type aliases for a single concrete type can be exported
```

`Foo` is now exported like any other alias for a class.

## Reject `\c_api\` methods with a 128-bit integer where C has no matching type

You could export a method that takes or returns an `I128` or a `U128` to C on any platform. On x86-64 Windows, C and Pony pass these numbers in different ways, so the C code compiled but got wrong values. On 32-bit platforms, C has no 128-bit integers, so the header didn't compile. On arm64 Windows, Microsoft's C compiler doesn't have them either.

`ponyc` now reports an error for a `\c_api\` type on Windows and on 32-bit platforms if one of the methods that it exports takes or returns an `I128` or a `U128`. It's an error even if your C code never calls the method, or if the type is in a package that you only use. Nothing changes on other platforms.

Export a class that has only the methods you need instead.

Before:

```pony
use "buffered"

type \c_api\ Buffer is Writer
```

After:

```pony
use "buffered"

class \c_api\ Buffer
  embed _writer: Writer = Writer

  fun ref u32_le(data: U32) => _writer.u32_le(data)
```

Pony code that passed a `Writer` to C has to pass a `Buffer` now. The object is a `void*` in C, so you don't get an error if you pass the wrong one.

To pass a 128-bit integer on these platforms, use two `U64`s.

## Fix C headers for `\c_api\` methods with parameter names that C can't use

The C header that `ponyc` writes for a `\c_api\` type had the names of the Pony parameters in it. Some names that are fine in Pony mean something else in C, and then the header didn't compile. That could be a C keyword like `int`, a type like `size_t`, a macro like `linux`, or `pony_this`, which is what the header called the receiver.

```pony
class \c_api\ Buffer
  fun fill(int: I64, size_t: USize) => None
```

The names are in comments now, so you can use any name that Pony allows:

```c
extern void Buffer_fill(void* /* this */, int64_t /* int */, size_t /* size_t */);
```

## Fix `ponyc` exiting with 0 after an error when `--pass` stops it early

With `--pass expr`, `--pass completeness`, `--pass verify` or `--pass final`, `ponyc` could print an error and still exit with 0. That happened when the error was in an argument of a call that infers its type arguments, and the argument had a type in spite of the error:

```pony
primitive P
  fun arr[A: Any val](x: Array[A]) => None

  fun f(c: Bool, a: Array[U8]) =>
    arr(while c do break (let n: U8 = ""; a) else a end)

actor Main
  new create(env: Env) =>
    None
```

`ponyc` now exits with 255 for these programs, as it does for other errors. A full build already failed.

If you use the `pony_compiler` library with a limit such as `PassExpr` or `PassFinaliser`, you now get the errors for these programs. Before, you got a `Program`.

## Fix crashes and rejected programs from wrong subtype checks

`ponyc` could reject a valid program when the methods of a generic interface return the same interface with its type arguments reordered or dropped. This one failed with "receiver type is not a subtype of target type":

```pony
interface T[A, B, C]
  fun drop(): T[A, None, B]
  fun swap(): T[B, A, B]
  fun name(): String

class G[A, B, C]
  fun drop(): G[A, None, B] => G[A, None, B]
  fun swap(): G[B, A, B] => G[B, A, B]
  fun name(): String => "G"

actor Main
  new create(env: Env) =>
    let t: T[None, String, None] = G[None, String, None]
    env.out.print(t.swap().drop().name())
```

The same could happen with an interface that has several generic methods that return it again, such as a `map_left` and a `map_right`, and with two recursive type aliases that are the same type, written with different numbers of levels.

These programs compile now, and a `match` or an `iftype` that tests for such a type can take a branch that it skipped before. `ponyc` still stops when the types keep getting larger, or when a comparison takes too many steps.

Other programs compiled although `ponyc` couldn't decide whether a type is a subtype of an interface. It treated the type as not being one, and there was no error. A `match` could then take the wrong case or crash, and a method call could crash. Now that's a compile error. Here, comparing `Grow[U8]` with `Loop` leads to `Grow[Wrap[U8]]`, then to `Grow[Wrap[Wrap[U8]]]`, and never ends:

```pony
class Wrap[A]

class Grow[A]
  fun next(): Grow[Wrap[A]] => Grow[Wrap[A]]

interface Loop
  fun next(): Loop

actor Main
  new create(env: Env) =>
    let any: Any ref = Grow[U8]
    match any
    | let l: Loop => env.out.print("loop")
    else
      env.out.print("something else")
    end
```

This program printed "something else". Now it fails with "cannot decide whether Grow[U8 val] is a subtype of Loop, and the program uses both". An `iftype` condition that `ponyc` can't decide is an error too. So is using two types like `Array[X]` and `Array[Y]` when `ponyc` can't decide whether they're the same type.

`ponyc` reports the error when a program uses both types, even if it never uses a value of the first type as the second one, so it can reject a program that ran correctly. To fix the error, change the interface to a trait, and list it after `is` on the classes that should be subtypes of it:

```pony
trait Loop
  fun next(): Loop

class Grow[A] is Loop
  fun next(): Grow[Wrap[A]] => Grow[Wrap[A]]
```

## Fix slow compilation of default arguments that call methods with default arguments

When a default argument called a method and used that method's own default argument, the extra time and memory that `ponyc` needed at least doubled with each level:

```pony
primitive Defaults
  fun first(x: U8 = Defaults.second()): U8 => x
  fun second(x: U8 = Defaults.third()): U8 => x
  fun third(x: U8 = 0): U8 => x
```

The cost was small with a few levels, but a program with 16 levels needed several gigabytes of memory. Generic methods reached that with fewer levels. Now 8 levels need about as much time and memory as none.

## Rename the completeness pass to flow

The `completeness` pass is now called `flow`. The pass checks that variables and fields have a value where they're used, that nothing uses a variable after a `consume`, that a `let` or `embed` field is assigned only once, and that a constructor gives every field a value. The old name only described the last of those.

There's no alias for the old name. If you stop the compiler at that pass, change the name you give to `--pass`:

```bash
# Before
ponyc --pass=completeness

# After
ponyc --pass=flow
```

The output of `--pass-timings` and `--pass-timings-json` uses the new name too.

If you use the `pony_compiler` library, change `PassCompleteness` to `PassFlow`. Its number is still 11.

```pony
// Before
CompileSession(path, package_paths where limit = PassCompleteness)

// After
CompileSession(path, package_paths where limit = PassFlow)
```

## Fix slow compilation of type arguments when type aliases repeat

A type alias can use another alias more than once, and that alias can do the same with the next one:

```pony
interface I
  fun i(): U8

interface J
  fun j(): U8

type X0 is (I val & J val)
type X1 is (X0 & (J val & X0))
type X2 is (X1 & (J val & X1))
// and so on

class V[A: Any val]

primitive P
  fun f(x: V[X2]) => None
```

The time to compile a type argument like the `X2` in `V[X2]` doubled with each alias. With `X20`, it took a few seconds, and with `X25`, more than a minute. Now both take a fraction of a second.

## Fix errors and extra code for a `repeat` condition that can't be reached

If the body of a `repeat` always leaves the loop, the `until` condition can't run. `ponyc` generated no code for the condition itself, but it still compiled the types and methods that only the condition uses. You could also get errors for them, although the condition never runs. For example, this program didn't compile, because `Grow.apply` calls itself with a new type argument each time:

```pony
class C[A]

primitive Grow
  fun apply[A](): Bool => Grow.apply[C[A]]()

actor Main
  new create(env: Env) =>
    repeat
      env.out.print("once")
      break
    until Grow.apply[U8]() end
```

Code in such a condition could also turn off garbage collection in the method, for example if it consumed a variable that you still used after the loop. The program could use a lot more memory then.

Now `ponyc` still type checks the condition, but it doesn't compile the types and methods that only the condition uses. If an object literal in the condition is a primitive, its `_init` and `_final` still run.

## Fix a crash with generic lambdas that leave out types

If you leave out a type in a lambda, it comes from the type that the lambda is used as. If that type's method has type parameters, and so does the lambda, `ponyc` crashed when you called the lambda:

```pony
interface val Same
  fun apply[A: Any val](a: A): A

actor Main
  new create(env: Env) =>
    let f: Same = {[B: Any val](b) => b }
    env.out.print(f[String]("hi"))
```

`b` got the type `A`, which belongs to the method of `Same`. Now it's a `B`, and the program prints `hi`. If you left out only the result, or only the type of the parameter, you got the error "function body isn't the result type". That works now too.

If a lambda is used as a union of interfaces, and one of them has a method with as many type parameters as the lambda, those with a different number no longer count. So `{(n) => n + 1 }` works for `(Same | {(U8): U8} val)`, where you had to write the types before.

If the numbers are different, the lambda no longer gets a type that uses the type parameters of the method. This compiled before if `Same` is an `interface ref`, and it's an error now:

```pony
let f: (Same | Any val) = {(b) => b } val
```

Write the types instead:

```pony
let f: (Same | Any val) = {(b: String): String => b } val
```

The lambda's type parameter also no longer gets the constraint of the method's. If both had the same name, this compiled before, and it's an error now, because `A` can be any `val` type in the lambda:

```pony
interface val Show
  fun apply[A: Stringable val](a: A): String

let f: Show = {[A: Any val](a) => a.string() }
```

Write the constraint in the lambda too:

```pony
let f: Show = {[A: Stringable val](a) => a.string() }
```

## Fix `--thin-lto` builds rejecting some `\noalloc\` calls on an intersection

A release build made with `--thin-lto` rejected some `\noalloc\` methods that call a method on an intersection, even though nothing in them allocates:

```pony
trait T
  fun \noalloc\ m(a: (U32, String)): None

interface I
  fun m(a: (U32, (String | None))): None

class C is T
  new create() => None
  fun \noalloc\ m(a: (U32, (String | None | Main))): None => None

class D is T
  new create() => None
  fun \noalloc\ m(a: (U32, (String | None | Main))): None => None

actor Main
  new create(env: Env) =>
    f(C)
    f(D)

  fun \noalloc\ f(x: (T & I)): None => x.m((1, "a"))
```

The error said `function 'Main_box_f_oo' is marked \noalloc\ but performs an indirect call (bare lambda)`, although the program has no bare lambda. It could happen when the methods in the intersection had different parameter or result types. This program now compiles.

## Fix the capability of `this->` in the `_init` and the `_final` of a primitive

The runtime called the `_init` and the `_final` of a primitive with a `box` receiver, so `this->` was `box` in them. It should be `val`, as it is when you call a method directly on the primitive, such as `P.f()`. An `iftype` on `this->` could choose the wrong branch. This program printed "not val":

```pony
use @printf[I32](fmt: Pointer[U8] tag, ...)

class Holder

primitive Which
  fun apply[A: Any #any]() =>
    iftype A <: Any val then
      @printf("val\n".cstring())
    else
      @printf("not val\n".cstring())
    end

primitive P
  fun _init() => Which[this->Holder ref]()

actor Main
  new create(env: Env) => None
```

Now `this->` is `val` there, and the program prints "val". `ponyc` now also checks the `_final` of a primitive for that. If the code that runs for a `val` isn't valid, for example because it allocates in a method with `\noalloc\`, you get an error now. Nothing changes for the `_final` of a class or an actor.

## Fix rejection of `this` in a constructor when an argument sets the last field

In a constructor, you can call a `ref` method on `this` or pass it as a `ref` once every field has a value. The arguments of a call run before the call uses `this`, so one of them can set the last field. `ponyc` rejected that when the argument set the field in every case of an exhaustive `match` without an `else`:

```pony
primitive Red
primitive Blue

class Paint
  var code: U8

  new create(color: (Red | Blue)) =>
    mix(match color | Red => code = 1; U8(1) | Blue => code = 2; U8(2) end)

  fun ref mix(n: U8): U8 => n
```

This failed with "receiver type is not a subtype of target type". It now compiles. So do `this~mix(match ... end)` and `palette_of(this).count = match ... end`, where `palette_of` takes a `Paint ref`.

## Fix the `type_api` query of `pony-agent-server` for an `iso` and a `trn`

For a variable that's an `iso` or a `trn`, the `type_api` query had the wrong methods in `callable` and `not_callable`:

```pony
class Foo
  var n: U8 = 0
  fun ref change(x: U8) => n = x
  fun ref hold(x: Foo ref) => None
  fun iso finish() => None

class C
  fun f(x: Foo iso) =>
    x.change(1)
    x.hold(recover Foo end)
```

For the `x` in `f`, it said that you can't call `change` and `hold`, but this compiles. It also said that you can call `finish`. But that needs a value that isn't in a variable anymore, such as `consume x`. For a value like that, most of the methods that you can call were in `not_callable`.

Now `change` and `hold` are in `callable`, and `finish` is in `not_callable`. You can call `hold` only with some arguments, so its parameter has the new field `argument_caps`. It has the capabilities that the argument can have, `["iso^"]` in this case. If you can't use the result of a method, the method has the new field `return_usable` with the value `"no"`. If that depends on a type argument or a type alias, the value can be `"depends"`.

With `"cap":"iso"` or `"cap":"trn"`, the answer is for a variable with that capability.

For a union, `callable` could have a method that you can't call, because the members' methods need different capabilities, such as `fun ref` and `fun val`. It isn't there now.

Bare functions, such as `fun @f()`, are in `callable` now. They were in `not_callable`.

## Reject an `addressof` in `_final` on a method that can send a message

In a `_final`, you can't create actors or send messages. `ponyc` checks the methods that you call there. It also rejected the `addressof` of a behavior, because C can call it. But it accepted the `addressof` of any other method, even one that creates an actor or sends a message:

```pony
use @register[None](callback: @{(Maker): None}, maker: Maker)

actor A

primitive Maker
  fun make() => A

class C
  fun _final() =>
    @register(addressof Maker.make, Maker)
```

If C calls `make` while `_final` runs, it creates an actor. Now `ponyc` checks the method in an `addressof` like the method in a call. This program gives the error "_final cannot create actors or send messages". The same is true in each method that your `_final` calls.

The receiver must have one concrete type, as for a call. So you also get this error if its type is, for example, a trait, a union or a bare lambda type such as `@{(): None}`.

`ponyc` also rejected a `_final` because of an `addressof` of a behavior in a branch of an `iftype` that doesn't run for the type arguments of the receiver. That compiles now.

## Reject a bare lambda that can send a message as an FFI argument in `_final`

In a `_final`, you can't create actors or send messages. But you could pass a bare lambda that does so to a C function:

```pony
use @register[None](callback: @{(): None})

actor A

primitive Maker
  fun @make() => A

class C
  fun _final() =>
    @register(@{() => A})
    @register(Maker~make())
    let callback = @{() => A}
    @register(callback)
```

If C calls the lambda while `_final` runs, it creates an actor. Now each of these calls gives the error "_final cannot create actors or send messages". The same is true in each method that your `_final` calls.

`ponyc` checks the body like the body of a method that you call. So you also get this error if the lambda calls a method on a value whose type is, for example, a trait or a union.

You can still pass a value whose type is a bare lambda type, such as a field `let callback: @{(): None}` of an actor. The type doesn't say which lambda it is, so `ponyc` doesn't check it. That way, the `_final` of an actor can pass a stored callback to a C function that unregisters it.

## Fix matches that could give two `iso` references to one object

A match can't tell a `Source[C iso]` from a `Source[C iso^]`, because a `^` in a type argument doesn't exist at run time. `ponyc` treated the two as different types when the `^` was in a definition, such as the trait that a class provides or the parameter of a method:

```pony
class C

trait Source[A]
  fun name(): String

class Cell is Source[C iso^]
  fun name(): String => "cell"

class Tank is Source[C iso]
  fun name(): String => "tank"

primitive Example
  fun apply(x: (Cell | Tank)): String =>
    match x
    | let s: Source[C iso] => s.name()
    else
      "none"
    end
```

A `Cell` isn't a `Source[C iso]`, so it had to go to the `else`. It did, until some other part of the program used a `Source[C iso^]`. Then the first case took it. With a method that takes or returns an `A`, a match like that could give you two `iso` references to one object.

You now get the error "this capture violates capabilities" for such a match or `as`. To fix it, write the type argument the same way in the definition and in the match. Both classes are then a `Source[C iso]`, so the `else` has to go too:

```pony
class Cell is Source[C iso]
  fun name(): String => "cell"

primitive Example
  fun apply(x: (Cell | Tank)): String =>
    match x
    | let s: Source[C iso] => s.name()
    end
```

You can also keep the definitions and match on `Cell` and `Tank` instead of `Source[C iso]`.

It's also an error now when a guarded case can keep a reference to an object that a later case takes as `iso` or `trn`, and a `^` in a definition hid that both cases can take the object. If the guard only reads the object, move its test to an `if` in one case body.

In a generic method, `ponyc` can leave out an unsafe case instead of giving an error, when that case couldn't take any other value. The value then goes to the next case or to the `else`. Calls whose type arguments differ only in a `^` share one copy of the method, so the case is left out for all of them, also for a call where it is safe. Such a program still compiles, but can take another case than before.

`ponyc` can't always compare two types with and without each `^` when their type arguments have more than 8 `iso` or `trn` types together, or a recursive type alias that holds one. You can then get an error for a match that's safe, or for a value that the garbage collector has to trace, even if your code has no `^`. Use simpler types there.

Some valid matches compile now. With `class Cell is Source[C iso^]`, matching a `Source[C iso]` with `Cell` gave the error "this pattern can never match". This works only for a class or trait without type arguments. With `class Cell[X] is Source[C iso^]`, matching a `(Cell[U8] | Source[C iso])` with `Cell[U8]` is an error now. There, write the type argument the same way in the definition and in the match.

A type alias now gives the same result as the type it stands for. With `type Iso is C iso^`, a pattern that can never match, such as `G[C iso!]` for a `G[Iso]`, is an error now, as it already was for a `G[C iso^]`.

## Report an error in a shared `match` case body only once

When several patterns share the body of a `match` case, ponyc reported a mistake in that body once for each pattern:

```pony
actor Main
  new create(env: Env) =>
    match env.args.size()
    | 1 | 2 | 3 =>
      let s: String = U8(1)
      env.out.print(s)
    end
```

That gave you the same "right side must be a subtype of left side" three times. Now you get it once. A line under an error, such as "an error can be raised here", isn't repeated for each pattern anymore either.

ponyc also reported some mistakes in the names of a `with` block two times, such as `with x = a, x = b do`, which uses the name `x` again. Now you get those once too.

If the patterns capture a variable, as in `| let a: U8 | let a: String =>`, you can still get an error for each pattern, because the variable can have a different type in each.

## Fix a `match` with a type parameter not being exhaustive

If the type of a value had a type parameter in it, some `match` expressions weren't exhaustive although their cases cover everything. This happened with a case for `Bool`, and with a tuple:

```pony
class A
primitive N

primitive P
  fun bool_case[U: (Bool | A ref)](y: U): U32 =>
    match \exhaustive\ y
    | let b: Bool => 1
    | let a: A => 2
    end

  fun in_a_tuple[U: (U8 | A ref)](y: U): U32 =>
    match \exhaustive\ (y, N)
    | (let b: U8, let n: N) => 1
    | (let a: A, let n: N) => 2
    end
```

`ponyc` gave the error "match marked \exhaustive\ is not exhaustive" for both. Without `\exhaustive\`, the type of the `match` had a `None` in it. Now both are exhaustive, as they already were without the type parameter.

If you added an `else` to such a `match`, you now get an error, because that code can't run. Remove it:

```pony
primitive Q
  // Before
  fun f[U: (Bool | A ref)](y: U): U32 =>
    match y
    | let b: Bool => 1
    | let a: A => 2
    else
      0
    end

  // After
  fun g[U: (Bool | A ref)](y: U): U32 =>
    match y
    | let b: Bool => 1
    | let a: A => 2
    end
```

A further case after the ones that cover everything is an error too. That is also new if you wrote the cases `true` and `false` in place of `let b: Bool`. You can also get an error where you handled the `None`.

## Fix rejection of a `_final` that calls a generic method which can't send a message

A `_final` can't create an actor or send a message, and neither can the methods that it calls. For a generic method, `ponyc` checked the body without the type arguments of the call. So it rejected this program, although the method only creates an actor if `X` is an `A`:

```pony
actor A

primitive Maker
  fun make[X: Any #any]() =>
    iftype X <: A then A end

class C
  fun _final() =>
    Maker.make[U8]()
```

`ponyc` gave the error "_final cannot create actors or send messages". Now this program compiles.

`ponyc` could also crash on a `_final` that calls a method of a generic type. That happened if a type argument had a field with the name of a method that the code calls on it in a branch of an `iftype` that never runs.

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

## Fix wrong subtype answers for types with `iftype` specializations

Whether a type is a subtype of an interface can depend on whether a method of the type and a method of the interface are ever chosen for the same type arguments. When `ponyc` couldn't show that they never are, it took the type not to be a subtype. That could be wrong:

```pony
interface val Reads
  fun apply[A: Any val](): (U8 | String)
  fun apply[A: Any val](): U8 iftype A <: U8

class val Text
  fun apply[A: Any val](): (U8 | String) => "text"

interface val UsesReads
  fun f[M: Reads](): (U8 | String)
  fun f[M: Reads](): U8 iftype M <: Text

primitive Strings
  fun f[M: Reads](): (U8 | String) => "string"

primitive Check
  fun apply[A: Any val](): String =>
    iftype A <: UsesReads then "a UsesReads" else "not a UsesReads" end

actor Main
  new create(env: Env) =>
    env.out.print(Check[Strings]())
```

`Text` isn't a `Reads`, so no `M` is a `Text`, and the second `f` of `UsesReads` never applies. `Strings` is a `UsesReads`, but the program printed "not a UsesReads". Now it prints "a UsesReads".

Because more types are subtypes now, a `match` case or a specialization for `Strings` that comes after one for `UsesReads` is an error, since it's never chosen. Put the one for `Strings` first.

Sometimes `ponyc` can't tell whether two methods are ever chosen for the same type arguments. A program that needs the answer now gets an error that says "cannot decide", so some programs that compiled before no longer do. This one printed "not a Reader", and now it's an error:

```pony
interface val PutsAny
  fun box put(t: Stringable val)

class val Sink[X: Stringable val]
  fun box put(t: X) => None

interface val Reader[P: Stringable val]
  fun read[M: P, N: Any val](): (U8 | String)
  fun read[M: P, N: Any val](): U8 iftype N <: Sink[M] val and N <: PutsAny val

primitive Text
  fun read[M: String val, N: Any val](): (U8 | String) => "text"

primitive Check
  fun apply[A: Any val](): String =>
    iftype A <: Reader[String val] then "a Reader" else "not a Reader" end

actor Main
  new create(env: Env) =>
    env.out.print(Check[Text]())
```

In most cases, you can fix it by giving the type the interface's specializations, with the same guards and result types, before its own. If `ponyc` then says that one of the type's own specializations is unreachable, remove that one:

```pony
primitive Text
  fun read[M: String val, N: Any val](): (U8 | String) => "text"
  fun read[M: String val, N: Any val](): U8
    iftype N <: Sink[M] val and N <: PutsAny val => 0
```

It's also an error if a class has a method of its own and `ponyc` can't decide the guard of an inherited specialization of that method. Some of those classes ran the wrong method before. To fix it, write the method without a guard and all of its specializations in the class, so it doesn't inherit any of them.

## Fix `ponyc` rejecting some functions that return `None`

`ponyc` ignores the value of the last expression in a function that returns `None`. It didn't do that when the return type was a type alias for `None`, such as `Unit` here:

```pony
type Unit is None

actor Main
  new create(env: Env) =>
    greet(env)

  fun greet(env: Env): Unit =>
    let name = "Pony"
    env.out.print("Hello, " + name)
    name.size()
```

`ponyc` reported `function body isn't the result type` for `greet`. It now accepts the function, and treats an alias for `None` like `None`. The same goes for a viewpoint such as `this->None`.

If the whole body of such a function is a string, the string is now its docstring, as it is with `None`.

`ponyc` also rejected functions such as `fun f(x: None ref): None ref => x`, which return the value of their body as a `None ref`, `None iso` or `None trn`. They now compile.

## Fix release builds misapplying `\noalloc\` across intersections and unions

Release builds could reject valid programs even when no `\noalloc\` method called the failing code. This happened when a program called a bare method on an intersection such as `(T & I)` or a method on a union such as `(T | I)`, where `T` declared the method `\noalloc\` and `I` did not. The compiler checked methods on types that satisfied `I` without implementing `T` as if those methods were `\noalloc\`, and also treated calls through a union as `\noalloc\` even when those calls boxed arguments or results. That caused link-time `\noalloc\` errors for allocations, boxing, FFI calls, or bare lambda calls in unrelated methods:

```pony
trait T
  fun \noalloc\ @m(a: U128): String

interface I
  fun @m(a: U128): String

class HasT is T
  fun \noalloc\ @m(a: U128): String => "ok"

class NotT
  fun @m(a: (U128 | None)): String => recover val String(1) end

primitive P
  fun both(x: (T & I)): String => x.m(1)
  fun on_i(x: I): String => x.m(1)

actor Main
  new create(env: Env) =>
    P.both(HasT)
    P.on_i(NotT)
```

These programs now compile.

The reverse bug also occurred: release builds could accept a `\noalloc\` method that called a non-`\noalloc\` bare method through an interface (via a non-`\noalloc\` helper) when the program also contained an unrelated call on `(T & I)`. Release builds now reject those calls if a method that they can run allocates, whether or not an unrelated `(T & I)` call exists.

Release builds also no longer reject valid `\noalloc\` calls on generic trait intersections such as `(T[U8] & I)` when another type in the program implements `T` with different type arguments (such as `T[U128]`). Valid `\noalloc\` calls also compile in any call order when an unselected `ifdef` branch contains an object literal.

Release builds now consistently reject a `\noalloc\` virtual call on a union such as `(T | U)` if calling through the union boxes a parameter into a member's signature or a member's result into the union's signature, and the optimizer can't remove the box. To keep the call `\noalloc\`, give the union members matching unboxed parameter and result types, or match on the union before calling the method.

## Fix compiler crash with a lambda or an object literal in an inherited method

`ponyc` could crash when a type inherited a method with a lambda or an object literal in it. It crashed when the literal had a viewpoint with a type parameter on the left, such as `A->Foo ref`, or a lambda type on the right, such as `box->{()}`. The literal could be in the method's body or in a default argument. This program now compiles:

```pony
class Foo

trait T
  fun f(): String =>
    let l = {[A: Any #read](x: A->(Foo ref | None)): String => "ok"}
    l[Foo](None)

  fun g(x: Any val = {(y: box->{()}) => None} val): String =>
    "ok"

class C is T
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.f())
    env.out.print(C.g())
```

## Fix false `clashing definitions` error for a lambda or an object literal in a default argument

When a type takes a method from two traits, the method's default arguments have to be the same in both. `ponyc` rejected some defaults that differed only in how the types in a lambda or an object literal were written. It did so if only one of them wrote out a type's default capability, such as `{(y: Foo) => None} val` and `{(y: Foo ref) => None} val` for `class Foo`. It also did so if only one wrote out a default type argument, such as `G[U8]` and `G[U8, U8]` for `class G[X, Y = U8]`, or if the traits had different names for a type parameter, such as `{(y: X) => None} val` in `trait A[X]` and `{(y: Y) => None} val` in `trait B[Y]`. Each of these pairs now matches.

## Fix false `clashing definitions` error for a method whose type parameter is bounded by a type parameter of the trait

A type can take one method from two traits if the signatures are the same. `ponyc` rejected some that are the same once the traits have their type arguments. It did so when the constraint of the method's type parameter was a type parameter of the trait, the two traits' constraints for the trait's type parameter had different capabilities, such as `Any val` and `Any #any`, and a type in the signature named the method's type parameter. This program now compiles:

```pony
trait val T1[B: Any val]
  fun f[A: B](x: (A | None) = None): U8

trait val T2[B: Any #any]
  fun f[A: B](x: (A | None) = None): U8

trait val T is (T1[U8] & T2[U8])

primitive C is T
  fun f[A: U8](x: (A | None) = None): U8 => 1

actor Main
  new create(env: Env) =>
    env.out.print(C.f[U8]().string())
```

A signature that has the method's type parameter on the left of a viewpoint, such as `A->D`, can still get an error.

## Fix rejection of `this` in a constructor when it goes through another expression

In a constructor, the arguments of a call run before the call uses its receiver. So an argument can set the last field, and the receiver can then use `this` as a `ref`. `ponyc` rejected that when the argument set the field in every case of an exhaustive `match` without an `else`, and `this` was the value of an `if` or another control expression, was in a tuple, was matched on, was the receiver of a `.>` call, or set the type of a local or a type argument:

```pony
primitive Red
primitive Blue

class Gallery
  var count: U8 = 0
  fun ref add(n: U8) => count = count + n

primitive Galleries
  fun of(paint: Paint ref): Gallery => Gallery

class Paint
  var code: U8

  new create(color: (Red | Blue), flag: Bool, other: Paint ref) =>
    Galleries.of(if flag then this else other end)
      .add(match color | Red => code = 1; U8(1) | Blue => code = 2; U8(2) end)
```

This failed with "argument not assignable to parameter". It now compiles, and so does an assignment such as `Galleries.of(if flag then this else other end).count = match ... end`.

In code like this, `ponyc` could also take `this` to be a `tag` without an error. Now it's a `ref`, as it is after a statement that sets the last field. That matters if a type is inferred from it, or if you pass it to a method of an `iso` or a `trn`, which can take only sendable arguments. If your code needs the `tag`, write the type:

```pony
    // Before
    Runner.start({()(self = this) => self.tick()}).add(match ... end)

    // After
    let me: Paint tag = this
    Runner.start({()(self = me) => self.tick()}).add(match ... end)
```

## Fix wrong errors, crashes and slow compiles in match checks

When a class provided an interface, and the interface provided a trait, ponyc treated the class as something that could match the trait. It can't, because an interface is never a subtype of a trait. That gave you an error for a valid match:

```pony
trait T
interface I is T
class C is I
class D is T

primitive P
  fun apply(x: (C val | D ref)) =>
    match x
    | let t: T ref => None
    end
```

A `C` can't match `T ref`, but the compiler rejected the match because it would need to tell a `val` from a `ref` at run time. This now compiles.

ponyc also accepts some matches that it rejected because of a case with a guard. That error means that a later case could take the same object with another capability. ponyc gave it for some types that can never be the type of one object.

ponyc also finds more patterns that can never match, and those are errors now. With the types above, this compiled, and the `T` case never ran:

```pony
primitive Q
  fun apply(x: (C val | None)) =>
    match x
    | let t: T val => None
    | None => None
    end
```

Remove the pattern that can never match:

```pony
primitive Q
  fun apply(x: (C val | None)) =>
    match x
    | None => None
    end
```

You also get this error for three other kinds of patterns:

* An interface that a class would fit if one of its methods had another receiver capability, such as `fun ref f()` in the class and `fun f()` in the interface.
* An interface that a class would fit if a type argument in a method's signature had another capability. For example, a `fun f(): Array[String ref] ref` never fits a `fun f(): Array[String box] ref`.
* A generic type whose type arguments can never be the ones of the matched value. For example, a `Box[(Named & Aged)]` is never a `Box[Both[A]]` for a class `Both`.

ponyc also finds more unsafe matches where you define a generic method. In this program, only the `^` in `K` keeps a `K[A]` from being an `I[C iso]`, and that `^` doesn't exist at run time:

```pony
class C
class G[X]
interface I[X]
  fun f(): G[X] val
class K[A]
  fun f(): G[C iso^] val => recover val G[C iso^] end

primitive R
  fun apply[A](x: (K[A] | None)) =>
    match x
    | let i: I[C iso] => None
    end
```

Before, this compiled, and the case with `I[C iso]` never ran. Now it's an error. Write the type argument the same way in both places:

```pony
class K[A]
  fun f(): G[C iso] val => recover val G[C iso] end
```

ponyc also no longer crashes when it checks a match on a type with a recursive type alias in a type argument, such as `Box[J]` with `type J is (None | Array[J])`, and no longer takes exponential time to check some matches on types with many type parameters.

## Fix rejection of literals with several lambda types in a constraint

The compiler rejected a lambda, or an object literal with a generic method, if the constraints of the type parameters had more than one lambda type. The first error message named a type that only the compiler uses:

```pony
actor Main
  new create(env: Env) =>
    let f = {[A: ({(A): U8} | {(A): U16})](a: A) => None}
```

```
Error:
main.pony:3:19: can't find definition of '$1$1'
```

These literals now compile.

In the type parameters of types and their methods, such constraints did compile, but each additional lambda type could double the time that the compiler spent on the constraint. A constraint with ten of them could take several seconds. Now it takes about as long as the same constraint with named interfaces.

## Fix wrong default type arguments made from a type alias

The default of a type parameter can be made from another type parameter, such as `X!` or `box->X`. If the type argument for `X` was a type alias that is declared later in the package, the default could get the wrong capability:

```pony
actor Main
  new create(env: Env) => None

  fun f(x: Pair[Doc iso]): Pair[Doc iso, Page iso!] => x

class Pair[X, Y = X!]

class Page
type Doc is Page
```

Here, `Pair[Doc iso]` is `Pair[Doc iso, Page iso!]`, but the compiler made it `Pair[Doc iso, Page ref!]`, so this program was an error. It compiles now. The order of the declarations no longer matters.

## Fix viewpoint types behind type aliases being accepted in constraints

A type parameter's constraint can't be a viewpoint type, such as `box->String ref`. The right side of `<:` in an `iftype` condition or guard can't be one either. `ponyc` reported an error when the viewpoint type was written there directly, but could accept it when it came through a type alias:

```pony
type W is box->String ref
type Id[X] is X

primitive P
  fun f[A: W](a: A) => None
  fun g[A: Id[box->String ref]](a: A) => None
  fun h[A](a: A): Bool => iftype A <: W then true else false end
```

All three methods are now errors, as they already were without the aliases. If your code has such a constraint, write the type that the viewpoint gives. Replace this:

```pony
type W is box->String ref

primitive P
  fun f[A: W](a: A) => None
```

with this:

```pony
primitive P
  fun f[A: String box](a: A) => None
```

You can still use such an alias for a parameter, a field, or a type argument of a class. That includes a class in a constraint, such as `Array[W]`.

## Allow a capability set without a type in a type parameter's constraint

The constraint of a type parameter can now be a capability set alone, such as `#send`. Before, you had to write a type in front of the set, as in `Any #send`, and that rejected each type that isn't a subtype of `Any`:

```pony
class \nosupertype\ Secret

actor Mailbox[A: #send]
  var _last: (A | None) = None

  be put(value: A) => _last = consume value

actor Main
  new create(env: Env) =>
    Mailbox[Secret iso].put(recover Secret end)
```

`Mailbox[Secret iso]` is an error with `[A: Any #send]`, because a `\nosupertype\` type is never an `Any`. It compiles with `[A: #send]`. In the same way, a type parameter without a constraint can be the type argument for `[A: #any]`, but not for `[A: Any #any]`.

You can also combine a set with a type or with other sets. `[A: (Stringable #read & #share)]` accepts only a `Stringable val`, because `val` is the only capability in both sets. `[A: (Array[U8] ref | #share)]` accepts an `Array[U8] ref`, or any type that is `val` or `tag`.

When the constraint is only a set, as in `[A: #send]`, it says nothing about the type. So `A` has no methods in the body, and it isn't a subtype of `Any`.

A capability set without a type doesn't accept an `iso^` or a `trn^` type argument, except for `#send*`, which accepts an `iso^`, and `#any*`, which accepts both. `[A: #any]` means the same as `[A]`, so it still accepts both.

A method whose type parameter has no constraint can now override one whose type parameter has a constraint, because it accepts every type argument that the other one does. That was an error before. It's still an error if the constraint has `#send*` or `#any*`.

## Reject calls on an intersection with different kinds of methods

No object can have both a bare method and an ordinary method with the same name. So no object can have the type `(A & B)` in this example, and the call can never run:

```pony
interface A
  fun @m(): U32

interface B
  fun m(): U32

primitive P
  fun f(x: (A & B)): U32 => x.m()
```

`ponyc` compiled it anyway, although the same call on `(A | B)` was already an error. Now both are errors. You get the same error for a constructor and a method with the same name, for a type parameter whose constraint is such an intersection, and in a branch of an `iftype` that narrows a type parameter to one.

It's also an error if the intersection is a member of a union, as in `((A & B) | C)`. That call could run with a `C`, and it worked before. To fix it, remove the intersection from the union.

Before:

```pony
primitive P
  fun f(x: ((A & B) | C)): U32 => x.m()
```

After:

```pony
primitive P
  fun f(x: C): U32 => x.m()
```

You can still use `(A & B)` as a type argument of generic code whose constraint is only `A` or only `B`.

## Fix wrong default type arguments with a generic type alias

`ponyc` rejected some valid programs with "can't find definition of 'Y'", or crashed. It happened when a type parameter's default used another type parameter in a viewpoint such as `box->X`, or with a `!` or a `^`, and the type argument for `X` was a generic type alias that was declared later or in another package:

```pony
class C
  fun f(a: Pair[Id[U8]]) => None

class Pair[X, Z = Array[box->X]]

type Id[Y] is Y
```

If `Id` was declared before `C`, the program compiled. Now it compiles in either order.

If a different type or type parameter named `Y` was in scope where `Pair` was used, there was no error, and the default had that type in it. Now the default has the alias's type argument in it. A program that relied on the wrong type no longer compiles.

## Fix lost objects and wrong method calls with types that differ only in a `^`

The garbage collector could free objects that a program still used. It could happen if the program had two types that differ only in a `^` inside a type argument, such as `Box[String iso]` and `Box[String iso^]`. The program then read memory that had been freed, or crashed.

One case was a tuple in a union. The two types could be anywhere in the program:

```pony
class val Name
  let s: String
  new val create(s': String) => s = s'

class Box[A]

type Entry is (((U8 | None), Name val) | (U8, Name tag))

actor Main
  let _entries: Array[Entry] = []

  new create(env: Env) =>
    Box[String iso]
    Box[String iso^]
    _entries.push((None, Name("pony".clone())))
```

A `match` on `(None, let n: Name val)` can read the `Name`, but the collector could free its string first. Objects in fields and messages could be lost in the same way.

It could also happen without a tuple. If a `match` took an object out of one union, and the program stored it in another union that holds it with a different capability, the program could crash.

The collector could also read the fields of an object that the program holds only as `tag`, while the actor that owns the object changed them.

A method call in a generic class could run the method of another class. This could happen if the program used the generic class with both types, such as `Hold[String iso]` and `Hold[String iso^]`.

The collector now keeps the objects that the program can read, and doesn't read the fields of the ones held only as `tag`. The calls run the right method, with one exception. If a generic class with a type parameter `A` calls a method on a type made from `A!`, such as `T[A!]`, the call can still run the method of another class. To avoid that, use the generic class with only one of the two types.

Some programs that compiled before now give an error. Before, such a program could run the wrong method, read freed memory, or read the fields of an object while another actor changed them.

* "cannot decide whether V is a subtype of T[P], and the program uses both". You get this if a type argument is a recursive type alias that holds an `iso` or `trn` type. You also get it if the type arguments of the two types together hold more than 8 `iso` or `trn` types and differ in more than a `^`. To fix it, put some of those types in a class, and use that class in the type argument. You can also get the error if the comparison of a class and an interface never ends. To fix that, declare that the class provides the interface with `is`.
* "the compiler can't decide how to trace a value of this type for garbage collection". You get this in a generic class that uses both `A` and `A!` in one union, such as `(Box[A] val | Box[A!] tag)`, if the program uses the class with two types that differ only in a `^`. To fix it, use the class with only one of the two types.

## Fix wrong type parameter bounds in generic methods

When a type parameter of a method was bounded by a type parameter of the class or interface around it, or by another type parameter of the method, `ponyc` could use the wrong bound and reject a valid program. In this one, `Z` can only be a `String`, so a `Give[String]` is a `Pick[String]`, but `ponyc` said it wasn't:

```pony
interface Pick[Q: Any val]
  fun box pick[Z: Q](z: Z): Q

class Give[A: Any val]
  new create() => None
  fun box pick[Z: A](z: Z): Z => z

actor Main
  new create(env: Env) =>
    let p: Pick[String] box = Give[String]
    env.out.print(p.pick[String]("picked"))
```

The same mistake affected `match`. An `Any box` that held a `Give[String]` didn't match `| let p: Pick[String] box`. It does now, so a `match` with such a pattern can take a different branch than it did before.

`ponyc` also accepted some generic methods that it should have rejected, because it used a type parameter of one method in place of another's. The programs could crash, or change a `val`. In this method, `z` can be mutable, so `z.m` can return a mutable `C`, but `ponyc` let the method use the result as a `C val`:

```pony
class C
  var n: U64 = 1

class I
  let c: C = C

  fun box m[Z: I #read](z: Z, v: I val): this->C =>
    let x: C val = z.m[I val](v, v)
    c
```

In this one, `Keep[A].same` returns the value that the `Keep` was made with, and not the value that it is called with, so a `Keep[A]` isn't a `Same`:

```pony
interface val Same
  fun box same[A: Any val](a: A): A =>
    let s: Same = Keep[A](a)
    a

class val Keep[X: Any val]
  let _x: X
  new val create(x: X) => _x = x
  fun box same[A: Any val](a: A): X => _x
```

Both are now errors.

For the same reason, `ponyc` rejected some valid calls. Here `r.g()` has the type that `r.f` takes for `a`, but this was an error:

```pony
class X

interface I
  fun box g(): this->X
  fun box f[A: I #read](r: A, a: this->X) =>
    r.f[C](C, r.g())

class C
  let _x: X = X
  fun box g(): this->X => _x
  fun box f[A: I #read](r: A, a: this->X) => None
```

## Fix an intersection not being a subtype of an interface with `iftype` specializations

An intersection is a subtype of an interface if its members have the interface's methods between them. If an interface method had `iftype` specializations, `ponyc` rejected the intersection unless one member had all of the specializations and the method without a guard. This was an error:

```pony
interface val Sizes
  fun size[X: Any val](x: X): (U8 | None)
  fun size[X: Any val](x: X): U8 iftype X <: U32
  fun size[X: Any val](x: X): U8 iftype X <: U64
  fun name(): String

trait val Small
  fun size[X: Any val](x: X): (U8 | None)
  fun size[X: Any val](x: X): U8 iftype X <: U32
  fun name(): String

trait val Large
  fun size[X: Any val](x: X): (U8 | None)
  fun size[X: Any val](x: X): U8 iftype X <: U64

primitive P
  fun apply(b: (Small & Large)): Sizes => b
```

A value of `(Small & Large)` has both specializations, so this compiles now. It also compiles if `Sizes` has one specialization with the guard `iftype X <: U32 or X <: U64`.

Code that checks the type at compile time also took the wrong branch. `iftype T <: Sizes` took the `else` branch for `T = (Small & Large)`, and a method specialization guarded by `iftype T <: Sizes` wasn't selected. They now treat `(Small & Large)` as a `Sizes`. If `ponyc` can't decide whether a member of the intersection has one of the methods, such an `iftype` can now be an error.

## Report unneeded `else` clauses, cases and casts on intersections that are an interface through several members

Because an intersection like `(Small & Large)` above is now a `Sizes`, a `match` or `as` from it to `Sizes` gets the same errors as one from any other subtype of `Sizes`. For example, with `b: (Small & Large)`:

```pony
match b
| let s: Sizes => env.out.print(s.name())
else
  env.out.print("else")
end
```

This compiled before and now fails with `match is exhaustive, the else clause is unreachable`. A later case after `| let s: Sizes` fails with `match contains unreachable cases`, and `b as Sizes` fails with `Cannot cast to subtype`. Remove the `else` clause, the later cases or the cast.

## Reject a bare lambda that uses a consumed field as an FFI argument

An assignment can consume a field and write it again. Until the write, no code can use the field. But you could pass a bare lambda that uses the field to a C function:

```pony
use @call[None](callback: @{(C ref): None}, c: C ref)

class K

primitive Sink
  fun apply(k: K iso) => None

class C
  var a: K iso = recover K end

  fun ref replace() =>
    a = (
      Sink(consume a)
      @call(@{(c: C ref) => c.a}, this)
      recover K end)
```

If C calls the lambda, the lambda uses the object that the `consume` gave away. When that object is sent to an actor, two actors can use it at the same time. Now the call of `@call` gives the error "can't pass this bare lambda to C while 'a' is consumed". You also get an error when a method that you call at that point passes such a lambda to C.

`ponyc` checks the lambda like a method that you call, so you get the error even if C only stores the lambda. You also get it if the lambda uses the same field of another object, or calls a method on a value whose type is an interface or a trait, such as `env.out.print("")`. To fix it, pass the lambda to C after the assignment. You can also pass it before the assignment, if C doesn't call it until the assignment is done.

You can still pass a value whose type is a bare lambda type, such as a field `let callback: @{(C ref): None}`, or an `if` that chooses between two lambdas. The type doesn't say which lambda it is, so `ponyc` doesn't check it.

## Fix StartProcess racing on reused process ids on Linux

On Linux, `StartProcess` previously created a child process and opened its monitoring handle (a pidfd) in two steps. If the child exited and the kernel reaped it during that gap, another process could take its pid, and `StartProcess` could monitor or signal that process by mistake. If opening the handle failed during that gap (for example, when the program ran out of file descriptors), `StartProcess` killed and waited on the unmonitored child by pid. That cleanup could kill a process that reused the pid and block a scheduler thread. On Linux 5.3 and later, `StartProcess` now creates the child process and its handle in one `clone3` call. Raw `clone3` bypasses `pthread_atfork` handlers and `LD_PRELOAD` `fork` interceptors. When the build lacks `clone3`, the system rejects `clone3` with an error other than `EFAULT` (such as under an errno-returning seccomp profile; under a seccomp policy that traps or kills the process, `StartProcess` does not fall back), or the program runs under ThreadSanitizer, `StartProcess` falls back to opening the handle after `fork`. On that fallback path, `StartProcess` checks that the pid still belongs to one of the program's children before using it, so another child of the same program that takes the pid can still be monitored or signaled. If opening the handle fails with an error other than `ESRCH`, `StartProcess` sends `SIGKILL` and calls `waitpid` on the child's pid: if the kernel reaps the child first, that `SIGKILL` can reach a process that reused the pid, and if another child of the same program takes the pid, `waitpid` can block a scheduler thread and reap that child. Reaping a child through its handle still requires Linux 5.4 and later; on Linux 5.3, or when a seccomp profile rejects `waitid` on a pidfd with `EINVAL`, `EPERM`, or `ENOSYS`, reaping falls back to waiting by pid.

## Fix capability soundness and target-type preservation in `as` casts

Casting an unconstrained type parameter with `as` to `iso`, `trn`, or a generic target type could succeed at runtime when the value had an incompatible capability, allowing code to mutate a `val` object:

```pony
class Foo
  var n: U64 = 0

primitive P
  fun f[T](x: T): Bool =>
    try
      ((consume x) as Foo iso).n = 5
      true
    else
      false
    end

actor Main
  new create(env: Env) =>
    let a: Foo val = Foo
    P.f[Foo val](a)
```

These unsafe casts now raise `error` at runtime instead of breaking reference capabilities. When the operand is a union combining an unsafe type parameter member with a safe member (such as `(T | Foo iso)` cast to `Foo iso`), compilation fails when instantiated with an incompatible type argument.

`as` casts now preserve the exact capability, `^`, and `!` of the target type:

- Casting a non-ephemeral value to a union that mixes an aliased type parameter with a non-ephemeral `iso` or `trn` member (such as `(T! | Foo iso)` or `(T! | Foo trn)`) now compiles.
- Casting a consumed value to a non-ephemeral `iso` or `trn` target (plain, tuple, or union, such as `(consume x) as Foo iso`, `(consume x) as Foo trn`, or `(consume x) as (T! | Foo iso)`) now produces non-ephemeral `iso` or `trn` instead of ephemeral `iso^` or `trn^`. Callers that bind, pass, or widen the cast result to `val` or `ref` must write `^` explicitly:

```pony
// Before
let y: Foo iso = (consume x) as Foo iso
let z: Foo val = (consume x) as Foo iso

// After
let y: Foo iso = (consume x) as Foo iso^
let z: Foo val = (consume x) as Foo iso^
```

- For a type parameter `P` constrained to `#any*`, casting an aliased operand to `P!` now compiles.
- Casting to `Foo iso!` or `Foo trn!` now produces `Foo iso!` or `Foo trn!` instead of `Foo tag^` or `Foo box^`.
- Casting an ephemeral operand to an ephemeral type-argument target (such as `make() as A^` with `A = Foo iso^`) now compiles and runs.

Matching or casting an aliased `iso!` or `trn!` operand against a trait or interface pattern now rejects unsound capability upgrades, such as matching `(T iso! | U val)` against `U val` when `T` and `U` are traits. Programs that relied on such an unsound `match` now fail to compile; match against a concrete class that does not implement the aliased trait instead:

```pony
// Before (fails to compile when T and U are traits)
match x // x: (T iso! | U val)
| let u: U val => ...
end

// After (B implements U and not T)
match x
| let b: B val => ...
end
```

Matching or casting a union containing `Any trn!` against a tuple pattern (such as `(Any trn! | (Foo box, NoSup iso))` matched against `(Foo box, NoSup iso)`) now treats `Any trn!` as `box` rather than `trn`, accepting valid tuple matches that previously failed.

## Fix release builds rejecting bare `\noalloc\` calls on intersections

Release builds could reject a valid `\noalloc\` call to a bare method on an intersection when a member with wider parameter or result types appeared before a narrower member, such as `(I & T)` instead of `(T & I)`. In the example below, `P.f` allocated a heap box for `y` to match `I`'s `(U128 | None)` parameter even though `X` is constrained to `T`, whose `@m` takes `U128`:

```pony
trait T
  fun \noalloc\ @m(a: U128): U128

interface I
  fun @m(a: (U128 | None)): (U128 | None)

trait Impl is T
  fun \noalloc\ @m(a: (U128 | None)): U128 =>
    match a | let n: U128 => n else 0 end

class C is Impl
class D is Impl
class E is Impl
class F is Impl
class G is Impl

primitive P
  fun \noalloc\ f[X: T ref](x: X, y: U128): U128 => x.m(y)

actor Main
  new create(env: Env) =>
    P.f[(I & T)](C, 1)
    P.f[(I & T)](D, 1)
    P.f[(I & T)](E, 1)
    P.f[(I & T)](F, 1)
    P.f[(I & T)](G, 1)
```

`ponyc` now compiles bare method calls on intersections the same way regardless of member order, so release builds accept the same `\noalloc\` programs for `(I & T)` and `(T & I)`.

## Fix slow compilation of behavior parameters with nested type aliases

The parameters of a behavior, an actor's constructor, and an `iso`, `trn` or `val` constructor of a class or struct have to be sendable. Checking that could take a very long time when a parameter's type was built from several levels of type aliases, and each level used the one below more than once:

```pony
trait val A
trait val B
trait val C

type P0 is A
type L1 is (P0 | B)
type R1 is (P0 | C)
type P1 is (L1 | R1)
type L2 is (P1 | B)
type R2 is (P1 | C)
type P2 is (L2 | R2)
// and so on

actor Main
  new create(env: Env) => None
  be apply(x: P2) => None
```

Each level of aliases doubled the time that `ponyc` spent on that parameter. With 22 levels, a program like this took 5 seconds to check. Now it takes less than a second, and another level adds very little.

## Reject inherited methods with conflicting type-alias capabilities

A type alias can apply a capability to a type parameter without changing which type parameter it refers to, as in `Id[A] val` where `type Id[A: Any #any] is A`. When a type inherited a method with the same name from two traits, `ponyc` ignored capability changes applied to a type parameter through a type alias. As a result, a class could inherit a default body from one trait under a conflicting signature from another and turn a `ref` into a `val`:

```pony
type Id[A: Any #any] is A

trait T1[A: Any #any]
  fun f(x: box->A): box->(Id[A] val)

trait T2[A: Any #any]
  fun f(x: box->A): box->A => consume x

class C[A: Any #any] is (T1[A] & T2[A])
```

`ponyc` now rejects `C` with a clashing method error regardless of the order of the types after `is`. It also rejects differing capabilities applied through a type alias in parameter types, return types, guarded method signatures, and method type parameter constraints, as well as `#send*` and `#any*` ephemerality differences (`A!` versus `A` or `A^`). When two traits provide `iftype` specializations whose guards differ in ephemerality or capabilities applied through a type alias, `ponyc` now treats those guards as distinct and rejects a type whose provided traits do not supply the same set of guards.

Programs that compiled before only because the compiler ignored differing capability changes on the same type parameter now fail with a clashing method error. To fix the error, align the capability in the traits or define the method locally in the implementing type.

Before:

```pony
type Id[A: Any #any] is A

trait T1[A: Any #any]
  fun f(x: box->(Id[A] ref))

trait T2[A: Any #any]
  fun f(x: box->(Id[A] val))

trait T[A: Any #any] is (T1[A] & T2[A])
```

After:

```pony
type Id[A: Any #any] is A

trait T1[A: Any #any]
  fun f(x: box->(Id[A] val))

trait T2[A: Any #any]
  fun f(x: box->(Id[A] val))

trait T[A: Any #any] is (T1[A] & T2[A])
```

An inheriting type still compiles without a clash when two traits' methods have differing capability changes that produce the same capability and ephemerality for every capability the type parameter's constraint permits. For example, `box->(Id[A] val)` matches `box->A` when `A: Any val` (including when instantiated with a concrete type such as `String val`), and `A^` and `A!` match `A` on `A: Any val` and `A: Any ref`. A constraint that permits `iso` also accepts `iso^`, and one that permits `trn` also accepts `trn^`. A constraint that permits `box` also accepts `trn` and `trn!`, and one that permits `tag` also accepts `iso` and `iso!`. As a result, `box->(Id[A] box)` clashes with `box->A` when `A: Any box`, `box->(Id[A] tag)` clashes with `box->A` when `A: Any tag`, and `A!` clashes with `A` when `A: Any #read`.

## Fix unsound types in an `iftype` on `A!` or `A^`

A condition such as `iftype A! <: Foo tag` is about the alias of `A`. The alias of an `iso` is a `tag`, so the branch runs for a `Foo iso` as well as for a `Foo tag`. The compiler treated `A` as a `Foo tag` in the branch, so a program could copy an `iso`, or use a `ref` as an `iso`. In the same way, `iftype A! <: Foo box` runs for a `Foo trn`, and the compiler treated `A` as a `Foo box`. In the branch of `iftype A^ <: Foo iso^`, it treated `A` as a `Foo iso^`, which also let a program copy the `iso`. `iftype` method specializations had the same problems, and a type that inherited such a method could run the wrong specialization. This compiled, and stored a `Foo ref` in a holder of a `Foo iso`:

```pony
class Foo
  var n: U8 = 0

class Holder[A: Foo #any]
  var _f: (A | None) = None

  fun ref put(y: Foo ref) =>
    iftype A! <: Foo tag then
      let z: A = y
      _f = consume z
    end

  fun ref take(): (A^ | None) => _f = None
```

In the branch, `A` can now have each capability that lets the condition hold. `let z: A = y` is an error, because `A` can be a `Foo iso`. After `iftype A^ <: Foo iso^`, `A` is a `Foo iso`. If a branch needs the narrower type, use a condition on `A`. The branch then doesn't run for the other capabilities:

Before:

```pony
primitive P
  fun f[A: Foo #any](a: A): (A, A) ? =>
    iftype A! <: Foo #share then (a, a) else error end
```

After:

```pony
primitive P
  fun f[A: Foo #any](a: A): (A, A) ? =>
    iftype A <: Foo #share then (a, a) else error end
```

This also makes some safe code an error. If `A` can be a `Foo trn`, the branch of `iftype A! <: Foo box` now accepts the same code as the branch of `iftype A <: (Foo trn | Foo box)`. The compiler rejects some uses of a value with such a type: reading a field, a match capture such as `| let x: Foo box`, a partial application such as `a~method()`, and a `for` loop over `a.values()`. It can also no longer use the value as a `Foo box` after a condition that doesn't name `Foo`, such as `iftype A! <: SomeTrait box` with `[A: Foo #any]`. Use `iftype A! <: Foo box` or `iftype A! <: (Foo box & SomeTrait box)` there. For the other uses, assign the value to a variable with the type `Foo box` first, and use that:

Before:

```pony
primitive P
  fun f[A: Any #any](a: A): U8 =>
    var sum: U8 = 0
    iftype A! <: Array[U8] box then
      for v in a.values() do sum = sum + v end
    end
    sum
```

After:

```pony
primitive P
  fun f[A: Any #any](a: A): U8 =>
    var sum: U8 = 0
    iftype A! <: Array[U8] box then
      let array: Array[U8] box = a
      for v in array.values() do sum = sum + v end
    end
    sum
```

The right side can also be a type parameter, as in `iftype A! <: B`. If `B` can be a `tag` or a `box` and can also have another capability, such as `[A: Foo #any, B: Foo #any]`, the branch can run for a `Foo iso` as `A` and a `Foo tag` as `B`. The compiler no longer accepts an `A` as a `B` there. Use `iftype A <: B` if the branch needs that. The branch then runs only if `A` is a subtype of `B`.

A condition on `A!` that uses `A` as a type argument on its right side, such as `iftype A! <: Equatable[A] box`, is an error if `A` can have a capability in the branch that `Equatable` doesn't allow for its type argument. `Equatable` allows only `#read`, and here `A` could be a `trn`. Use `iftype A <: Equatable[A] #read`.

## Fix rejection of `this` in a constructor when call arguments set the last field

In a constructor, the arguments of a call run before the call uses its receiver, and earlier arguments run before later ones. When an expression uses `this` as a `ref` and an argument sets the last unset field, `ponyc` rejected the call in these cases:

- An argument that takes its type from the parameter sets the last field, such as an array literal, a lambda whose capture sets the field, a partial application, an `iftype`, or an `if` or `match` with bare lambda branches.
- A later argument sets the last field after an argument that takes its type from the parameter, such as a lambda.
- A generic call passes `this` after an argument that takes its type from the parameter, or after a named argument written in another order.

For example, this constructor failed with "argument not assignable to parameter":

```pony
primitive Red
primitive Blue

class Gallery
  fun ref mix(codes: Array[U8]) => None

primitive Galleries
  fun of(paint: Paint ref): Gallery => Gallery

class Paint
  var code: U8

  new create(color: (Red | Blue), flag: Bool, other: Paint ref) =>
    Galleries.of(if flag then this else other end)
      .mix([match color | Red => code = 1; U8(1) | Blue => code = 2; U8(2) end])
```

These calls now compile. When an array literal sets a field of `this` for a `val`, `iso`, or `trn` parameter, `ponyc` rejects the assignment because the literal is implicitly recovered and expressions inside it cannot assign to a field of `this`.

## Allow a capability set without a type in an iftype condition

The right side of an `iftype` condition can now be a capability set alone, such as `#share`. The condition then depends only on the capability of the type argument:

```pony
actor Mailbox[A: #send]
  be put(value: A) => None

primitive Broadcast
  fun apply[A: #send](value: A, first: Mailbox[A], second: Mailbox[A]) =>
    iftype A <: #share then
      first.put(value)
      second.put(value)
    else
      first.put(consume value)
    end
```

Two actors can have the same `val` or `tag`, so `Broadcast` sends it to both mailboxes. Only one actor can have an `iso`, so that goes to the first one. Before, you had to write `iftype A <: Any #share`. That condition is false for each type that isn't a subtype of `Any`, such as a `\nosupertype\` class.

You can combine a set with a type or with other sets, as in `iftype A <: (Stringable #read & #share)`, and use one for each element of a tuple, as in `iftype (A, B) <: (#send, #share)`.

With a `^`, a set has `iso^` in place of `iso`, and `trn^` in place of `trn`. `iftype A <: #send^` is true for `iso^`, `val` and `tag`. `iftype A <: #send` is true for `iso`, `val` and `tag`. `iftype A <: #send*` is true for all four. A `^` changes nothing for `#read`, `#share` and `#alias`.

If you remove the `Any` from `Any #send` or `Any #any`, the result can change. `Any #send` is also true for an `iso^`, and `Any #any` for an `iso^` or a `trn^`. `#send` and `#any` are false for these. So in a method with `[A: #any]`, `iftype A <: #any` is false when `A` is an `iso^`, although the constraint accepts it. To include `iso^` and `trn^`, use `#send*` or `#any*`.

This is only for the type parameters of a method. An `iftype` on a type parameter of a class gives one result for both `iso` and `iso^`, and one for both `trn` and `trn^`, unless the constraint has `#send*` or `#any*`. So `#send` can be false for an `iso` if the program also uses the class with an `iso^`.

A set says nothing about the type. So if a value of any type can meet the condition, as with `#share` or `(String val | #share)`, a value from the `then` branch has the type `A` after the `iftype`, and not a narrower one.

The `iftype` guard of a method can't have a capability set, with a type or without one.

## Fix `ponyc` rejecting valid `iftype` arguments to fixed FFI parameters

Previously, `ponyc` rejected a direct `iftype` argument to a fixed parameter of a declared FFI call when the branches did not combine into a valid type that fits the parameter. Passing branches such as `Pointer[U8]` and `Pointer[I32]`, `NullablePointer[A]` and `Pointer[A]`, `USize` and `Pointer[A]`, or a bare lambda and `Pointer[A]` to a `Pointer[None]` parameter failed because structs and bare types cannot belong to a union. Passing a branch that fits the parameter only under the `iftype` condition (such as `Array[A] ref` under `iftype A <: U8` to `Array[U8] box`) failed with a parameter mismatch.

Now `ponyc` checks each value-producing branch of a direct `iftype` argument against the declared FFI parameter type. For a `Pointer[None]` parameter, branches can be `Pointer[A]`, `NullablePointer[A]`, `USize` (passed as a raw pointer address), or a bare lambda. Variadic (`...`) arguments and arguments to parameters declared with an ephemeral `iso^` or `trn^` capability (such as `Pointer[None] iso^` or `(T iso^ | None)`) remain unchanged, and `ponyc` does not recover constructor calls in FFI `iftype` branches.

## Fix release builds rejecting classes that implement a `\noalloc\` trait behaviour

Release builds could reject a valid program when a non-actor class implemented a trait's `\noalloc\` behaviour with a `\noalloc\` `tag` function that took a wider parameter type, even when no `\noalloc\` function called that method. Calling the behaviour through the trait boxed the argument (such as `U128` into `(U128 | None)`), and the compiler reported a `\noalloc\` heap-allocation error at link time:

```pony
class Holder
  var v: (U128 | None) = None
  new iso create() => None

trait tag T
  be \noalloc\ m(a: U128, h: Holder iso)

class tag C0 is T
  fun \noalloc\ tag m(a: (U128 | None), h: Holder iso) =>
    h.v = a

class tag C1 is T
  fun \noalloc\ tag m(a: (U128 | None), h: Holder iso) =>
    h.v = a

primitive P
  fun f(x: T, h: Holder iso) =>
    x.m(1, consume h)

actor Main
  new create(env: Env) =>
    P.f(C0, Holder)
    P.f(C1, Holder)
```

These programs now compile. A `\noalloc\` function that calls the trait behaviour through a non-`\noalloc\` helper still fails the `\noalloc\` check when a subtype boxes an argument and the optimizer can't remove the box.

## Require type arguments to have the same capabilities

`ponyc` let you use an `Array[U64 box]` as an `Array[(U64 | U64 box)]`, because every `U64` is a `U64 box`. In memory they're different: one holds numbers and the other holds pointers. This program printed an address, when it should print `5`:

```pony
actor Main
  new create(env: Env) =>
    let a = Array[U64 box]
    let b: Array[(U64 | U64 box)] = a
    b.push(5)
    try env.out.print(a(0)?.string()) end
```

The same mistake could make a `match` run the wrong case, let you change a `val`, or call a specialization that the compiler had ruled out.

A class, actor, struct, primitive or trait with type arguments is now the same type as another one only if the capabilities in those type arguments are the same too, `^` included. Interfaces are still compared by their methods. `Array[(C ref | C box)]` and `Array[C box]` are two different types, and using one as the other is an error. That includes programs that worked before, such as this one:

```pony
class Account
  var balance: U64 = 0

primitive Report
  fun total(accounts: Array[Account box] box): U64 =>
    var sum: U64 = 0
    for account in accounts.values() do
      sum = sum + account.balance
    end
    sum

actor Main
  new create(env: Env) =>
    let accounts: Array[(Account ref | Account box)] = [Account; Account]
    env.out.print(Report.total(accounts).string())
```

Before:

```pony
let accounts: Array[(Account ref | Account box)] = [Account; Account]
```

After:

```pony
let accounts: Array[Account box] = [Account; Account]
```

`(Account ref | Account box)` and `Account box` are still the same thing for a value. You can pass one where the other is expected.

`ponyc` used to shorten a type argument like `(C ref | C box)` to `C box`, but not everywhere. It now keeps both members, and so does a type alias of `(C ref | C box)`. If you mean `C box`, write `C box`. Here's where you can notice it:

- **Constraints.** `(C ref | C box)` doesn't fit a constraint of `C box` or `C #read` anymore. An alias of `(C ref | C box)` used as a constraint now accepts `C ref`.
- **Constructors.** With `type R is (C ref | C box)`, you can't write `R` to create a `C`.
- **Traits.** A class can't get the same trait from two places as `T[C box]` and as `T[(C ref | C box)]`.
- **Inferred type arguments.** When a type argument is inferred from a value with a type like `(C ref | C box)`, it's `C box`. If you need the longer type, write it. `Box(c)` becomes `Box[(C ref | C box)](c)`, and the array `[c]` becomes `[as (C ref | C box): c]`. Two arguments that give `C box` and `(C ref | C box)` for the same type parameter are an error.
- **`iftype`, specializations and `match`.** They can give another answer. This printed `a C box` and now prints `something else`, because a type that allows `C ref` isn't limited to `C box`:

```pony
class C

class Box[A]
  fun kind(): String => "something else"
  fun kind(): String iftype A <: C box => "a C box"

actor Main
  new create(env: Env) =>
    env.out.print(Box[(C ref | C box)].kind())
```

This also fixes a crash. When a type argument was a union with the same tuple twice, such as `((U64, U64) | (U64, U64))`, a program could use two memory layouts for one type.

## Fix a crash on a call after a field's `consume` when a constraint rules out a type

After you consume a field, and until you assign it again, you can't call a method that could use the field. If the object's type is a type parameter, `ponyc` checks the types in its constraint. It also counted types that the object can't have at that point, so it rejected some valid programs and crashed on others. This program crashed it:

```pony
trait Named
  fun name(h: Holder)

class val Safe is Named
  fun name(h: Holder) => None

class Bad is Named
  fun name(h: Holder) => h.data = recover Data end

class Data

class Holder
  var data: Data iso = recover Data end

  fun ref run[A: (Bad ref | Safe val)](a: A) =>
    data = (send(consume data); iftype A <: Named #share then a.name(this) end; recover Data end)

  fun send(d: Data iso) => None

actor Main
  new create(env: Env) =>
    Holder.run[Safe](Safe)
    env.out.print("ok")
```

`Bad.name` uses `data`. But in the `iftype`, `A` has to be a `Named #share`, and a `Bad ref` isn't one. So `A` is a `Safe val`, and `Safe.name` doesn't use `data`. Now the program compiles.

`ponyc` still rejects some valid calls. If there are too many combinations of types, it stops before it has checked them all. If the constraint has a `B!` in it, or the `iftype` condition has a `B!` or a `B^` in it, where `B` is another type parameter, `ponyc` doesn't use the types in `B`'s constraint to rule out other types. For example, it rejects `a.name(this)` with `[B: (Bad val | Safe val), A: ((Bad ref | Safe val) & B!)]`.

## Alias non-last tuple elements so earlier elements cannot mutate a `val`

Tuple literals evaluate their elements left to right, so every element before the last stays live while later sibling elements run. Previously, `ponyc` kept each tuple element's unaliased capability even when the element was not ephemeral (`iso` or `trn` instead of `iso^` or `trn^`). A program could place a non-ephemeral `iso` reference in an earlier tuple element, consume or swap that binding into a `val` in a later element, and then mutate the `val` object through the earlier element:

```pony
class X
  var n: U64 = 0

actor Main
  new create(env: Env) =>
    let x: X iso = recover iso X end
    var v: (X val | None) = None
    ((x, (v = consume x))._1).n = 5
```

`ponyc` now aliases non-ephemeral components of every non-last element in a tuple literal while keeping ephemeral components ephemeral (`iso^` and `trn^` stay ephemeral, non-ephemeral `iso` becomes `iso!` (`tag`), and non-ephemeral `trn` becomes `trn!` (`box`)). The last element of a tuple literal keeps its capability because no later sibling element evaluates after it.

Code that reads or mutates a non-ephemeral `iso`, or mutates a non-ephemeral `trn`, through a non-last element of a tuple literal without consuming it now fails to type check; consume the element into the tuple or operate on the variable directly. Generic functions that build a tuple literal from non-last expressions of an unconstrained type parameter `A` must return `A!` in non-last positions:

Before:

```pony
fun mutate_through_tuple(x: X iso) =>
  ((x, U8(1))._1).n = 5

fun pair[A, B](f1: {ref(): A}, f2: {ref(): B}): (A, B) =>
  (f1(), f2())
```

After:

```pony
fun mutate_through_tuple(x: X iso) =>
  ((consume x, U8(1))._1).n = 5

fun pair[A, B](f1: {ref(): A}, f2: {ref(): B}): (A!, B) =>
  (f1(), f2())
```

In `itertools`, `Iter.zip`, `Iter.zip2`, `Iter.zip3`, and `Iter.zip4` now return iterators yielding tuples with aliased non-last element types (`Iter[(A!, B)]^`, `Iter[(A!, B!, C)]^`, `Iter[(A!, B!, C!, D)]^`, and `Iter[(A!, B!, C!, D!, E)]^`) because calling a later iterator's `next()` could move an `iso` or `trn` element returned by an earlier iterator into a `val` reference. Callers zipping `val`, `ref`, `box`, or `tag` iterators are unaffected; callers zipping an `iso` or `trn` iterator (or an unconstrained generic type parameter `A`) in a non-last position now receive the aliased type (`tag` for `iso`, `box` for `trn`, or `A!`):

Before:

```pony
fun zip_pair[A, B](i1: Iterator[A], i2: Iterator[B]): Iter[(A, B)]^ =>
  Iter[A](i1).zip[B](i2)
```

After:

```pony
fun zip_pair[A, B](i1: Iterator[A], i2: Iterator[B]): Iter[(A!, B)]^ =>
  Iter[A](i1).zip[B](i2)
```

Ephemeral tuple elements (`(consume x, 1)`), functions that return a non-ephemeral value in the last element of a tuple (such as `ArrayPairs.next()` and `Iter.enum()`), tuples whose elements are auto-consumed in return position, variables bound to a tuple holding `iso` or `trn` elements (`let t: (X iso, U8) = (consume x, 1); t._1.n = 5`), destructuring assignment targets, `match` patterns, and `as` tuple casts continue to work as before.

## Fix `_final` rejecting calls on capability unions of one concrete type

Previously, `ponyc` rejected calls and method `addressof` expressions inside `_final` when the receiver was a union whose members all had the same concrete type with different capabilities, such as `(C ref | C val)` or `(Box[U8] ref | Box[U8] val)`, even when the target method could not create actors or send messages.

Now `ponyc` accepts non-sending calls and method `addressof` expressions on capability unions of one concrete type (including through type aliases, viewpoints, type-parameter constraints, and `iftype` narrowings). Calls and `addressof` expressions targeting methods that can create actors or send messages, as well as unions with distinct concrete types, distinct type arguments, or abstract members, remain rejected.

## Fix rejection of `\noalloc\` calls when a constraint rules out a type

If an object could have more than one concrete type, a `\noalloc\` method can only call `\noalloc\` functions on it. If the type of that object is a type parameter, `ponyc` checks the types in its constraint. It also counted types that the object can't have, so it rejected valid programs such as this one:

```pony
class Fast
  fun \noalloc\ tag name() => None

class Slow
  fun tag name() => None

class Slower
  fun tag name() => None

primitive Caller
  fun \noalloc\ run[A: ((Fast | Slow) & (Fast | Slower))](a: A) => a.name()

actor Main
  new create(env: Env) =>
    Caller.run[Fast](Fast)
    env.out.print("ok")
```

No type is both a `Slow` and a `Slower`, so `A` can only be a `Fast`, and `Fast.name` is a `\noalloc\` function. Now the program compiles. It also compiles if `Slow` and `Slower` are actors and `name` is a behaviour in them.

`ponyc` still rejects some valid calls where it has to rule out types. For example:

- It only counts `\noalloc\` functions of concrete types. A call with the constraint `((FastTrait | Slow) & (FastTrait | Slower))`, where `FastTrait` is a trait, is still an error, even if no actor in the program implements `FastTrait`.
- In a constraint such as `(B! & (Fast | Slow))`, where `B` is another type parameter, it doesn't combine the types in `B`'s constraint with the other types.
- If there are too many combinations of types, it stops before it has checked them all.

## Fix match and as capability checks on non-ephemeral iso and trn operands

`ponyc` previously treated a non-ephemeral `iso` or `trn` operand in a `match` or `as` expression as ephemeral when checking it against a trait, interface, or a pattern of the same type parameter. As a result, a `match` or `as` expression could alias a non-ephemeral `iso` as `val`, `ref`, `box`, `trn`, or `iso` (or a non-ephemeral `trn` as `val`, `ref`, or `trn`) without consuming it, creating duplicate mutable aliases or simultaneous mutable and immutable references to the same object.

`ponyc` now rejects these matches and casts at compile time. Consume the operand before matching or casting when transferring or changing the capability of an `iso` or `trn`:

```pony
// Before (compiled unsoundly; now fails to compile)
fun bad(x: Foo iso): Trait val ? =>
  match x
  | let y: Trait val => y
  else
    error
  end

// After (consumes x before matching)
fun good(x: Foo iso): Trait val ? =>
  match consume x
  | let y: Trait val => y
  else
    error
  end
```

## Fix compiler crash when an object literal provides a type parameter or concrete type

Previously, `ponyc` crashed instead of reporting a type error when an object literal had a type parameter or its enclosing concrete type (`class`, `actor`, `primitive`, or `struct`, directly or through a type alias) in its `is` provides list:

```pony
primitive P
  fun f[A](x: A) => object is A end

class C
  fun f() => object is C end
```

`ponyc` now rejects these object literals with the standard `invalid provides type` error.

## Reject tuples as FFI arguments in generic code

`ponyc` gives an error if you pass a tuple to a C function. It didn't do that in generic code, if the type argument was a tuple and the C function's parameter had a type such as `Any val`. The program compiled, and C got a pointer to an object with a copy of the tuple:

```pony
use @take_any[None](x: Any val)

primitive Wrapper
  fun wrap[A: Any val](x: A) =>
    @take_any(x)

actor Main
  new create(env: Env) =>
    Wrapper.wrap[(U8, U8)]((1, 2))
```

It's an error now. If C needs a pointer to such an object, assign the value to a variable with the type of the parameter first:

```pony
primitive Wrapper
  fun wrap[A: Any val](x: A) =>
    let any: Any val = x
    @take_any(any)
```

## Fix `String` methods that read or write memory outside of the string

Some methods of `String` used memory next to the string, in programs that don't use FFI:

- `delete` with a length of 0 could write a zero behind the string. After `chop`, that's the first byte of the other half, which can be a `val` that another actor reads.
- `at` could compare bytes in front of the string if the offset was before its start, and return `true` for text that isn't in the string.
- `read_int` could read a `0x` or `0b` prefix in front of the string if the offset was before its start, and return a number.
- `shift` and `push_utf32` could read a few bytes behind the string. That didn't change their results, but another actor could be writing there.

This printed `true`, because the byte in front of `part` is a "b":

```pony
actor Main
  new create(env: Env) =>
    let part: String val = "abcdef".trim(2, 5) // "cde"
    env.out.print(part.at("bcde", -4).string())
```

`delete` changes nothing now if the length is 0. For an offset before the start, `at` returns `false` and `read_int` returns `(0, 0)`.

`rfind` had a related bug. It searched the whole string if the offset was before the start, or too close to it for the text to fit. `"abcabc".rfind("abc", 0)?` returned 3. It raises an error now.

## Fix `Array.concat` writing outside of the array

`Array.concat` with a length could write outside of the array's memory if the iterator changed the same array, for example with `compact()`. The program could crash or change other objects. That can't happen any more.

An iterator over the same array now gets the elements that `concat` has just added, as it already did without a length. So `a.concat(a.values(), 0, 5)` adds 5 elements to an array of 3. It added 3 before. If you want each element once more, use `a.size()` as the length.

## Accept `USize` type parameters for `Pointer[None]` in FFI calls

You can pass a `USize` to a C function that takes a `Pointer[None]`, for an address that you have as a number. `ponyc` gave an error if the type of the argument was a type parameter, even if it could only be `USize`:

```pony
use @take[None](p: Pointer[None] tag)

primitive P
  fun direct[A: USize](a: A) =>
    @take(a)

  fun narrowed[A: Any val](a: A) =>
    iftype A <: USize then @take(a) end

  fun either[A: Any val](a: A) =>
    @take(iftype A <: USize then a else Pointer[U8] end)
```

These compile now.

## Report a `\c_api\` method with a union that can't be compiled

`ponyc` can't compile some unions of tuples, because it can't decide whether they are stored as a tuple. If a parameter or the result of a method in a `\c_api\` type was such a union, and the method wasn't exported because of another type, such as a tuple parameter, you got no error. The method was left out of the C header, and nothing told you about the union.

`ponyc` now reports the error, even if another type keeps the method from being exported.

## Reject bare lambdas that can't run in `runtime_override_defaults`

`Main.runtime_override_defaults` runs before the runtime starts, so it can only call functions on primitives. `ponyc` didn't check that for the body of a bare lambda. A program like this one compiled, and then crashed before `create` ran:

```pony
use @bsearch[Pointer[None]](key: USize, base: USize, n: USize, size: USize,
  compare: @{(USize, USize): I32})

actor A
  be go() => None

actor Main
  new create(env: Env) => None

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    @bsearch(1, 1, 1, 1, @{(key: USize, element: USize): I32 =>
      A.go()
      0
    })
```

`ponyc` now reports an error for `A.go()`. This goes for every bare lambda that `runtime_override_defaults` creates, and for the ones that the functions it calls create. It makes no difference whether anything calls the lambda, or whether C only calls it later, after the runtime has started.

## Fix `Array` using memory that it doesn't have after a very large length

If you made an `Array` for so many elements that their size in bytes doesn't fit in a `USize`, it got too little memory, but it said that it had space for all of them. After that, the program could crash, or read and change memory that belongs to other objects, without FFI:

```pony
actor Main
  new create(env: Env) =>
    let a = Array[U64]
    a.reserve((USize.max_value() / 8) + 1) // got 0 bytes
    a.push(1)
```

The program now stops with "out of memory", as it already did if the operating system didn't give it the memory. This goes for every method of `Array` that takes a length, such as `create`, `init`, `reserve`, `undefined` and `concat`.

If a length comes from outside of your program, compare it with the largest one that you expect before you make an array with it. Otherwise, someone can stop your program with a large number.

## Fix a large count making `Count` stop the program or write outside of its memory

`Count` in `binary_codec` made an array for as many elements as the count in the data said, before it looked at the data for them. With a very large count, that stopped the program with "out of memory". If the elements are larger than a byte, such as with `Count[U64, U64]`, some counts got the array too little memory, and `Count` then wrote the elements outside of it. If you decode data from someone that you don't trust, they could do that on purpose.

`Count` now makes room for only as many elements as the data has bytes, and the array grows if there are more. If the data runs out, you get `InsufficientData`.

`VariableSize` could return `MalformedData` for a very large size that the data is too short for. It now returns `InsufficientData`, as it does for smaller ones.

## Fix broken source links for inherited methods in `pony-doc`

If a type inherits a method from a trait or an interface in another package, the "[Source]" link of the method in the documentation from `pony-doc` went to a page that doesn't exist. For `class Apple is Equatable[Apple]` in a package `fruit`, the link for `ne` was `src/fruit/compare.md`. It's now `src/builtin/compare.md`.

`pony-doc` makes no page for a source file in which nothing is documented, such as one that only has private types. A method that comes from there now has no link.

## Fix garbage collection of objects beside a bare lambda in a union of tuples

In a union of tuples, two tuples can hold the same class with different capabilities, where one tuple also has a bare lambda and the other has another bare lambda or a `Pointer[None]`. For such a union, the garbage collector could treat an object as having the wrong capability.

In `((@{(): None}, C tag) | (Pointer[None] tag, C ref))`, it could follow the fields of a `C tag`. If the object belonged to another actor that was changing it, the program could crash.

In `((@{(): None}, C ref) | (@{(U8): None}, C tag))`, it treated every `C` as a `C tag`. It freed the objects in the fields of a `C ref` while the program still held the `C`, so their `_final` ran too early.

Both are fixed. A bare lambda can be held as a `Pointer[None]`, so in the first union the garbage collector can't tell a tuple with a real `Pointer[None]` from one with a bare lambda. It now treats the `C` in both as a `C tag`. So `_final` of an object in a field of a `C ref` in that union can now run while the program still holds the `C`. Before, it ran later. The program can't read that object, because a `match` can't take a `C ref` out of such a union.

## Fix a crash when actors use the same program with `pony_compiler`

With `pony_compiler`, several actors can have the same `Program`. They couldn't read it at the same time, though. Your program could crash if they looked up names that the program doesn't have, with `AST.find_in_scope`, `AST.get`, or `Program.apply`. The same goes for `AST.has_annotation`, which `AST.visit` uses, and for `AST.type_string`, `AST.ast_type_string` and `AST.get_print`.

Actors can now do all of these at the same time.

## Fix a `CompileSession` that succeeds for a program with an error

If a pass failed in a `CompileSession` from `pony_compiler`, and you called `continue_to` again, it could return `true`:

```pony
session.continue_to(PassVerify)     // false, 1 error
session.continue_to(PassVerify)     // true
session.continue_to(PassFinaliser)  // true
```

After an error in an earlier pass, such as a type that doesn't exist, the second call could also crash. Now, `continue_to` returns `false` for the pass that failed and every later one, and the errors stay the same.

A session that you create with `PassParse` as its limit didn't run the syntax pass when you continued it. That pass finds errors such as a field in a primitive or a behavior in a class, so you got no error for those, and `continue_to` could crash if a function had no body. It now runs that pass. `pony-lint` continues sessions this way, so it now reports those errors too when it checks a rule that needs types.

## Fix losing data that a peer sent before it reset a TCP connection

If a peer sent data and then reset the connection while your program was still sending, you could get `_on_closed()` without the data, although it had arrived. An HTTP server that rejects an upload can do that: it sends its response and closes the connection without reading the rest. A program that sends in small steps lost the response nearly every time.

After a send fails, you now get the data that's still there with `_on_received()`, and then `_on_closed()`. That means that `_on_closed()` usually doesn't come from inside your call to `send()` anymore, but shortly after it. In between, `send()` returns `SendErrorNotConnected`. If the connection is muted, it still closes right away. If you mute it before you have all of the data, it closes then, and you don't get the rest.

This needs an operating system that keeps the data after a reset, as Linux does.

## Fix a compiler crash and a repeated error for a `try` with a jump in it

`ponyc` only finds some errors when it generates code, such as a tuple as an argument of a C function in a generic method. If such an error was in the value of a `return` in a `try` or a `with`, and the value of that `try` or `with` is used, `ponyc` crashed:

```pony
fun f[A: Any val](a: A): U32 =>
  try return (@take(a); x()?) else 2 end
```

If the error was in the `then` clause of a `try`, and a `return`, a `break` or a `continue` left the `try`, you got the error twice.

You now get one error in both cases.

## Fix `RemoveDotSegments` taking very long for a long path

The time that `RemoveDotSegments` took grew with the square of the length of the path. A path of a few megabytes took minutes. `NormalizeURI` and `ResolveURI` use it, so a long URI from someone else could keep your program busy.

The time now grows with the length of the path. The result is the same.

## Fix a crash and very long times when compiling an I-Regexp pattern

`IRegexpCompiler.parse` and `IRegexpCompiler.compile` crashed your program for a very long pattern, such as one with 200,000 letters, or with 200,000 nested parentheses. A pattern in a JSONPath filter could do that too. You now get the "Pattern too complex" error, as you do for shorter patterns that are over the limit. If a pattern has a lot of parentheses but isn't complex otherwise, it compiles.

Some patterns took very long. One of 6 KB that has `\p{Lu}` 1,000 times in one pair of brackets kept your program busy for minutes. It now takes a fraction of a second.

The limit now also counts nested `?`, `*` and `+`, as in `((a?)?)?`, and nested alternatives, as in `(a|(b|(c|d)))`. A pattern with many thousands of those compiled before, and is now too complex.

## Fix wrong results when copying a `String` or an `Array` into itself

`String.insert_in_place`, `Array.copy_to` and `Array.copy_from` could give wrong results if you used one object as the source and the target, and the two parts of it overlapped. It depended on the C library. We saw it with musl, which Alpine Linux uses. On OpenBSD, the program could stop. We didn't see a problem on Linux with glibc on x86-64.

## Fix a rejected `struct` that inherits a method with `this` at the end of a sequence

A `struct` can inherit a method from a trait if the method uses `this` only to call something on it or to compare it. `ponyc` rejected the `struct` if `this` was the last expression in parentheses, as in `(noop(); this).m()`, although `(this).m()` is the same kind of use. It now accepts that.

## Fix an error for an object literal that provides a trait through an alias with a viewpoint

If an object literal provided a trait through a type alias such as `type AliasT is box->T`, and a local variable outside of it had the name of one of the trait's methods, you got an error:

```pony
trait T
  fun foo(): U8 => 1

type AliasT is box->T

actor Main
  new create(env: Env) =>
    let foo: U8 = 2
    let o = object is AliasT
      fun bar(): U8 => foo()
    end
```

`ponyc` said "provided method 'foo' clashes with field", because it took `foo` for the local. It's now the method, as it is with `object is T`.

## Show which code can leave a variable undefined

If you use a variable that only some paths assign, `ponyc` said that it's undefined, but not why. The error now also points at the branch or the loop that doesn't always assign it. This program has such a loop:

```pony
actor Main
  var _x: U8

  new create(env: Env) =>
    while true do
      _x = 5
      break
    end
    let y = _x + 2
```

`ponyc` now says:

```
Error:
main.pony:9:13: can't use an undefined variable in an expression
    let y = _x + 2
            ^
    Info:
    main.pony:5:5: '_x' isn't assigned on every path through this loop, because its body may not run
        while true do
        ^
    main.pony:5:11: ponyc doesn't use the value of a condition here, so it assumes that this one can be false
        while true do
              ^
```

The errors for a field that a constructor leaves undefined, for a local variable that isn't assigned in all code paths, and for an assignment whose old value is used, show this too.

## Let nested lambdas and object literals use variables from further out

A lambda or an object literal can use a variable from the code around it. If it was itself inside another lambda or object literal, it could only use what the outer one had. This didn't compile:

```pony
actor Main
  new create(env: Env) =>
    let say = {() =>
      let twice = {() => env.out.print("Hello"); env.out.print("Hello") }
      twice()
    }
    say()
```

`ponyc` said "cannot capture "env", variable not defined". You had to name the variable in the capture list of the outer lambda, as in `{()(env) => ... }`, and an object literal needed a field for it. Now the outer one captures the variable too, at every level.

This doesn't change what can capture at all. A bare lambda, a bare method, a default argument and a constructor that you write in an object literal still can't use a variable from outside.

## Fix `Readline` losing or misplacing what you type before the prompt

If you typed while a program that uses `Readline` still handled an earlier line, the text could end up in the wrong place or get lost:

- What you typed after the prompt could go in front of what you had typed before it. For example, you paste two lines and the start of a third, `thr`, and then type `ee`. The program got `eethr`. It now gets `three`.
- A backspace could do nothing in a line that you started before the prompt came.
- If you looked at an earlier line in the history when a pasted line was handled, you couldn't get back to the text that you were typing.

## Fix escape sequences missing from redirected output on Windows

On Windows, if you redirected the output of a program to a file or a pipe, everything that looked like an ANSI escape sequence was missing from what it wrote with `write` or `writev`. For example, `env.out.write("A\x1b[31mB")` wrote only `AB`. Bytes in binary data can look like an escape sequence too, and they were also missing.

The file or the pipe now gets these bytes. A console still shows escape sequences as colours and cursor movements. A `\n` is still written as `\r\n` on Windows.

## Fix `pony-dep clean` removing dependencies that only a subpackage uses

`pony-dep clean` only looked for `use "ext:..."` in the package that is directly in the source directory. If a package below it was the only one to use a dependency, `clean` removed that dependency. The same was true for a dependency that only a subpackage of another dependency uses.

`clean` now looks in every package in the source directory, and in every package of a dependency that it keeps. If it can't read one of them, it removes nothing. It also stops with an error if the source directory is inside of the `ext` directory, because it could remove the source then.

## Fix wrong results of `String.compare_sub` and `String.count`

- `compare_sub` with `ignore_case = true` ignored the case only to find out whether two letters are the same. If they weren't, it compared them with their case. So `"B"` came before `"a"`. Now it comes after it. For the same reason, upper case letters now come after the characters between `Z` and `a`, such as `_`, as lower case letters do.
- `compare_sub` returned `Less` if both offsets are outside their strings. Nothing is left to compare then, so it now returns `Equal`.
- `count` ignored `offset` if the two strings are equal. `"abc".count("abc", 1)` returned 1. It now returns 0.
- `"".count("")` returned 1. It now returns 0, as `count` does for an empty string in any other string.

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

## Fix `Path.rel` returning a wrong path for an absolute and a relative path

`Path.rel` returned a path that leads somewhere else if one of its arguments was absolute and the other one relative. For example, `Path.rel("a", "/b")` returned `..//b`, and joining that with `a` gives `b`. There is no right answer without the current directory, so `Path.rel` now raises an error, as it does for other paths without a relative path between them.

This doesn't change `Path.rel` on Windows, where it makes both paths absolute first. If the first argument is `.`, the result is still the second one, cleaned.

## Fix `pony-dep` waiting 60 seconds when a server closes the connection early

If a server closed the connection before a download was complete, `pony-dep` waited for 60 seconds and then reported "no data received for 60 seconds". It now reports "connection closed before the download finished" at once.

## Use the methods of all members for a call on a union or an intersection

When you called a method on an intersection like `(A & B)`, `ponyc` picked one of the members' methods, and often just the first one. Which calls compiled, and what type they returned, could change when you swapped the members. For a union, one member's method had to fit all the others.

A call now uses the methods of all the members. The order only makes a difference when the members' methods take a different number of parameters, when a partial application such as `x~f()` leaves out an argument, or when a `\noalloc\` method calls a behaviour through one of them.

On an intersection, an argument has to fit the parameter of at least one member. Both of these calls used to be errors, because each one only looked at the first member:

```pony
interface A
  fun f(x: U8): String
interface B
  fun f(x: U16): String
  fun b(): None

primitive P
  fun f(x: (A box & B box), n: U16): String => x.f(n)
  fun g(x: (B box & A box), n: U8): String => x.f(n)
```

On a union, an argument has to fit every member's parameter, and the call returns the types of all the members. This used to be an error too:

```pony
interface Reader
  fun get(): (String | None)
interface Counter
  fun get(): (U8 | None)
  fun count(): U8

primitive P
  fun f(x: (Reader box | Counter box)): (String | U8 | None) => x.get()
```

This also fixes a way to change an immutable object. With a constraint like `X: (A ref | B ref)`, a call on a `box` view of an `X` could return an `S ref`, even though `B`'s method returns a `this->S ref`. If the object was a `val`, you could then change its `S`. That's an error now.

Some calls that compiled before are errors now:

- **Arguments that get their type from the parameter.** With `A` and `B` as above, `x.f(1)` doesn't say whether `1` is a `U8` or a `U16`. The same goes for array literals, and for lambdas with a parameter that has no type.
- **Named arguments.** The members have to agree on which parameter has the name.
- **Results that don't go together.** If one member returns a `USize` and another one a `U8`, no method can return both. The same goes for a type parameter `X` and an unrelated type, because `X` can't be part of an intersection type. This also applies to the `eq` methods of a value that you use as a pattern in a `match`. And two tuples only go together if each pair of elements does.
- **Type parameters.** The members' methods need the same number of type parameters, and the call needs the same type arguments for all of them. If the members have different defaults, write the type arguments.
- **A `?` that isn't needed.** A call on an intersection can't raise an error if one of the members' methods isn't partial, so it can't have a `?`.
- **An `else` that isn't needed.** A call on an intersection can return a more specific type than before. If a `match` on the result now covers all of it, its `else` is unreachable, and you have to remove it.
- **Intersections in a union.** In `((A & B) | C)`, if `B`'s method can't take the call's type arguments, its result doesn't make the call's result narrower anymore.
- **Bare functions.** The members' methods need the same number of parameters.

Only the methods that the receiver can call count.

A partial application that leaves out an argument can also use another default than before. That happens if a union is in an intersection, or an intersection is in a union, and their members have different default arguments. If none of the methods is more specific than the others, write the argument to be sure which value it passes.

`addressof x.m` gives C a function with the new signature. If `x` is a union or an intersection, check that the C function calls it with those types. With `A` and `B` as above, `addressof x.f` used to take a number. Now it takes a `(U8 | U16)`, which is a pointer to an object in C.

Before:

```pony
primitive P
  fun f(x: (A box & B box)): String => x.f(1)
```

After:

```pony
primitive P
  fun f(x: (A box & B box)): String => x.f(U8(1))
```

## Fix `Promise.flatten_next` never resolving after its reject function returns a promise

The promise that `flatten_next` returns was never fulfilled or rejected if the original promise was rejected and the function that you gave for `rejected` returned a promise. So this program printed nothing:

```pony
use "promises"

actor Main
  new create(env: Env) =>
    let p = Promise[None]
    p.flatten_next[String](
      {(x: None) => Promise[String]},
      {() => Promise[String] .> apply("recovered")})
      .next[None]({(s: String) => env.out.print("got " + s)})
    p.reject()
```

It prints `got recovered` now. If the returned promise is rejected, the next one is rejected too.

## Fix `pony-dep` failing for a URL with an IPv6 address

`pony-dep` couldn't download from a URL with an IPv6 address, such as `http://[::1]:8000/foo.par`. It reported "DNS resolution failed". Now it connects to the address.

## Fix a rejected `for` loop over `this` in an inherited method

If a trait has a default method with `for x in this`, `ponyc` checked the calls of `has_next` and `next` as calls on the trait, even in a class that inherits the method. So it rejected some uses of the method: in `_final`, and while a field is consumed. This is an example:

```pony
trait Drains
  fun ref has_next(): Bool => false
  fun ref next(): U8 ? => error
  fun ref drain() =>
    for x in this do None end

class Queue is Drains

actor Main
  new create(env: Env) => None
  fun _final() => Queue.drain()
```

`ponyc` said "_final cannot create actors or send messages". It now looks at the methods of `Queue`, as it already did for `this.next()`. A `struct` still can't inherit such a method.

## Fix `Format` cutting a string off at a null byte

`Format` returned only the part of a string before its first null byte. `Format("a\0b")` returned `"a"`. A fill character of 0 had the same effect: with `AlignRight`, the result was empty as soon as it had any padding. A null byte no longer ends the result.

## Fix `http_client` accepting a chunked body larger than `max_body_size`

A server could send a body of any size to an `http_client` client in a chunked response, whatever the client's `max_body_size` was, by sending a very large chunk size. A client that collects the body could run out of memory. The client now reports `BodyTooLarge` for such a chunk.

Depending on how the data arrived, the client could also report `TooLarge` for a response whose headers or trailers have exactly `max_header_size` bytes, and for any response if a size limit was `USize.max_value()`. It accepts these responses now.

## Fix a TCP client using a full CPU core after a dual-stack connect

A TCP client in the `net` package that connects to a host name tries all of the host's addresses at the same time, and uses the first one that connects. The other attempts were left running. If an address never answered, such as an IPv6 address on a network without working IPv6, its attempt ran until the operating system gave up. On Linux that takes about two minutes.

Until then, a graceful close couldn't finish. When the server closed a TLS connection, the client used a full CPU core. When the client called `close()`, the server wasn't told that the connection had closed.

This also affected `http_client`.

The other attempts are now cancelled as soon as one address connects.

## Fix `TCPListener` in `net/notifier` keeping closed connections in memory

A `TCPListener` from `net/notifier` kept every connection that it accepted in memory until the listener closed. So the memory use of a server grew with each connection. In a test on Linux with short connections, that was about 11 KiB for each. A listener now releases each connection when that connection closes or fails to start.

If you close the listener in `on_connected()`, it now also closes the connection that `on_connected()` was called for. That connection stayed open before.

## Fix a TCP listener with a limit that stops accepting after TLS sessions can't start

A `TCPListener` in `net` accepts up to a number of connections at the same time, the `limit` that you give it. If the TLS session of a connection couldn't be created, that connection counted against the limit forever. After enough of these failures, the listener didn't accept anything any more. The same happened with a connection that was disposed before it had started. Now these connections stop counting when they end.

## Fix a `DTLS` session being unusable after a write of more than 16 KiB

A DTLS message can have at most 16,384 bytes, so `write()` on a `DTLS` session in `net` raises an error for a longer one. After that, the session couldn't be used any more, not even for short messages. Now only the message that is too long fails.

## Fix `Timers` keeping timers that have finished

If a `Timer` had no interval and its notifier returned `true`, which is the default, `Timers` often kept it after it fired. The timer and its notifier stayed in memory until you cancelled the timer or disposed of the `Timers` actor. A program that kept using one `Timers` actor for such timers used more and more memory. A late call to `Timers.cancel` also still called `cancel` on the notifier of a timer that had finished. And because `Timers` still had timers, it could keep a program from exiting for a while after you cancelled the last one.

`Timers` now drops a timer without an interval as soon as it has fired.

## Fix `Promise.add` not waiting for both promises if a type is `Any`

`Promise.add` makes a promise that is fulfilled when two others are. If the type of a value was `Any val`, `Any tag` or an interface without methods, it was fulfilled as soon as one of the two was. In place of the missing value, you got an internal object of the `promises` package.

It now waits for both values, whatever their types are.

## Fix compiler crash on an error inside a parenthesised `match` pattern

The compiler crashed without an error message if there was an error in a pattern with more than one expression in parentheses, and the last one was `true`, `false`, `_`, or a primitive such as `None`:

```pony
match b
| (env.oot.print("x"); true) => None
end
```

It now reports the error, here that `Env` has no `oot`.

## Fix `Iter` returning elements that don't exist if their type is `Any`

If the type of the elements of an `Iter` was `Any val`, `Any tag` or an interface without methods, `next` could return an internal object of the `itertools` package instead of the next element. It also never raised an error at the end, so a loop that called `next` until it got an error didn't end. This happened after `filter`, `filter_map`, `filter_stateful`, `filter_map_stateful`, `dedup`, `maybe`, `skip_while`, `step_by`, `take_while` and `unique`.

A `for` loop calls `has_next` first, which avoided the problem in most cases. But a `flat_map` after one of these methods started with the internal object, and `dedup` could lose the first element.

`next` now returns the next element, or raises an error if there is none.

## Fix `DTLS` sessions splitting long messages and losing some

A `DTLS` session in `net` returned a message of more than 1,024 bytes from `read()` in two parts. If more than about 16 KiB of data arrived in one `receive()`, or before the next `read()`, it lost some of the messages.

With `read()`, you now get one whole message at a time, whatever its size, and all messages that arrive.

A session also failed for good after some records that it should have ignored. With LibreSSL, one of them was a damaged record that arrived after the first message. With DTLS 1.3, messages that were on their way when you called `close()` could be lost. A session now ignores these records.

## Fix `VariableSize` waiting for more data if its size is too small

With `VariableSize` in `binary_codec`, the size field can say that the body is shorter than what the body codec needs. `decode` returned `InsufficientData` for that, although more data doesn't help. `FrameDecoder` therefore kept all data that it received from then on, and never called your notifier again. Anyone who could send you a frame with a wrong size could cause this.

`decode` now returns `MalformedData`, and `FrameDecoder` reports it with `frame_error`. `Many` also returns `MalformedData` if one of its elements is like this. Before, it returned the elements in front of it and ignored the rest.

## Fix `pony_bench` reporting a wrong median

If a benchmark had an even number of samples, and 20 is the default, `pony_bench` took the median from the wrong two samples. The reported median could be wrong. With two samples, `pony_bench` used 0 as the median.

## Fix `cli` rejecting help and options after a subcommand

If a command in `cli` had a required option and subcommands, `CommandParser` looked for that option as soon as it got to the subcommand. For a program `tool` with a required option `--server` and a subcommand `get`, these command lines gave the error `missing value for required option`:

```
tool help
tool help get
tool get --help
tool get --server=example.com
```

The first three now show the help, and the last one works like `tool --server=example.com get`.

There was also a problem with `string_seq` options of the parent command that have a value in the environment. If you gave the option after the subcommand, you got the value from the environment as well. Now you only get the values on the command line, as you do if you give the option before the subcommand.

The help option can no longer come from the environment. Before, `TOOL_HELP=true` made `tool` show the help instead of running a subcommand, but it had no effect without a subcommand.

## Fix `match` patterns whose type has a bare `eq`

A value pattern in a `match` is compared with the matched value by calling the pattern's `eq` method. A bare `eq`, one declared with `fun @eq`, did not work there. Most patterns with one were rejected with the error "eq cannot be called on this pattern", although `==` accepted the same values:

```pony
class P
  let x: U32
  new create(x': U32) => x = x'
  fun @eq(that: P box): Bool => that.x == 1

actor Main
  new create(env: Env) =>
    let c = P(1)
    let p: (P | None) = c
    env.out.print(match p | c => "equal" else "not equal" end)
```

A pattern with the type `iso^`, such as a call to a `new iso` constructor, was not rejected. Such a pattern called `eq` with the wrong arguments, and the result of the match was undefined. The compiler crashed on a pattern with the type `trn^`, and on some patterns whose type is an intersection.

All of these patterns now compile and call the bare `eq`. The program above prints `equal`.

## Fix the check of `\noalloc\` calls if a constraint leaves only one type

If the constraint of a type parameter has unions in an intersection, it can rule out some of the types in them. `ponyc` didn't always notice when only one concrete type was left.

A debug build accepted this call, although `A` can only be an `Act`, and a `\noalloc\` method can't call a behaviour. A release build failed in the linker, without the location of the call:

```pony
actor Act
  be name() => None

class Slow
  fun tag name() => None

primitive Caller
  fun \noalloc\ run[A: ((Slow tag | Act) & Act)](a: A) => a.name()
```

It's now an error at the call in both builds.

Other valid calls were rejected. In this example, `A` can only be a `Slow`, so the call is as good as one with the constraint `A: Slow tag`:

```pony
class Slower
  fun tag name() => None

class Third
  fun tag name() => None

primitive Caller
  fun \noalloc\ run[A: ((Slow tag | Slower tag) & (Slow tag | Third tag))](a: A) =>
    a.name()
```

This compiles now. So does a call on a value that is one class with different capabilities, such as a `(Slow val | Slow ref)`.

## Fix a closing TCP connection ignoring its idle timeout or using a full CPU

A `TCPConnection` that is closing still sends the data that it has, and then waits for the peer to close its side. `close()` cancelled the idle timeout. So a peer that stopped reading, or that never closed, could keep the connection in that state for as long as it liked, and your program wasn't told. The same happened without a call to `close()`, if the peer of a TLS connection sent `close_notify`. If that peer also closed its side for sending while the connection still had data to send, the connection used a full CPU until the peer went away.

The connection now waits without using the CPU, and the idle timeout keeps running. If nothing is sent or received for that long while the connection closes, you get `_on_idle_timeout()`, and then the connection hard closes and you get `_on_closed()`. This also goes for `HTTPClientConnection`, which has an idle timeout of 60 seconds if you don't set one.

A peer that still reads, even if it's slow, gets all of the data. To give it more time without any progress, call `idle_timeout()` in the callback or after `close()`, with a longer duration, or with `None` to wait without a limit.

A peer that keeps sending you something can still keep a closing connection open, because that resets the timer. So can every peer if there's no idle timeout, which is the default for a `TCPConnection`.

## Fix `Timer.abs` never firing for some times in the past

A timer that you create with `Timer.abs` for a time in the past fires at once. But if that time was before the computer started, the timer usually never fired. On some systems, time that the computer spent asleep counts as time before the start. A program that stored a deadline and set a timer for it after a reboot could miss the deadline.

These timers now fire at once too.

Times very far in the future had the opposite problem. A timer with an expiration of `U64.max_value()` nanoseconds fired at once, and a `Timer.abs` for a time centuries away could fire at once or much too early. Both now wait. The longest that a timer can wait is about 292 years after the computer started, and a later time is taken for that one.

## Fix `Time.perf_begin` and `Time.perf_end` letting other code into the measured block in release builds

`Time.perf_begin` and `Time.perf_end` stop the processor from moving instructions into or out of the code that you measure. In a release build, the compiler removed the instruction that does that. So the processor could run code from before `perf_begin` or after `perf_end` during the measurement. A build with `--debug` was correct.

## Allow FFI calls in the default methods of traits and interfaces

You can now call a C function in a default method or behaviour of a trait or an interface. Before, that was an error: `Can't call an FFI function in a default method or behavior`.

```pony
use @llabs[I64](x: I64)

trait Distance
  fun position(): I64

  fun from_zero(): I64 => @llabs(position())

class Point is Distance
  let _x: I64

  new create(x: I64) => _x = x

  fun position(): I64 => _x

actor Main
  new create(env: Env) =>
    env.out.print(Point(-5).from_zero().string())
```

The call uses the `use @` declaration in the trait's package. A type from another package that gets the method doesn't need a declaration of its own.

A struct can't get a default method that takes the address of a method of `this`, such as `@register(addressof this.callback)`. A struct needs its own version of such a method.

## Fix type aliases being rejected in the subject of an `iftype`

You couldn't use a type alias on the left side of `<:` in an `iftype` condition or guard, even when it stood for a type parameter. The compiler said that the subtype "must be a type parameter or a tuple of type parameters".

```pony
type Id[X] is X
type Pair[X, Y] is (X, Y)

primitive P
  fun one[A: Any val](a: A): String =>
    iftype Id[A] <: String val then a else "" end

  fun two[A: Any val, B: Any val](a: A, b: B): String =>
    iftype Pair[A, B] <: (String val, U8) then a else "" end

  fun guarded[A: Any val](a: A): String iftype Id[A] <: String val => a

  fun guarded[A: Any val](a: A): String => ""
```

All of these now compile. The aliases in a subject have to stand for a type parameter or a tuple of different type parameters. An alias can also add `!` or `^`. If that gives more than one of them, it's an error unless they're all `^`, so you can't use `Id[A!]^`.

This also fixes a valid `iftype` being rejected inside another one in an object literal or a lambda, when the outer one narrows the constraint of the inner one's type parameter. With `[A: Any #any, B: A]`, that's an `iftype` on `B` inside one on `A`.

## Accept more uses of objects that a `recover` block makes

Inside a `recover` block, code can use the objects that it makes there without restrictions. The compiler lost track of that for an object that the code reached through a field, a tuple element, a `.>` chain or another expression. It treated those like objects from outside the block, and rejected code like this:

```pony
class Order
  let lines: Array[Line] = Array[Line]
  var count: USize = 0

  new ref create() => None

class Line
  new ref create() => None

primitive MakeOrder
  fun apply(): Order iso^ =>
    recover iso
      let order = Order
      order.lines.push(Line)     // can't call method on non-sendable object
      let pair = (order, U8(1))
      pair._1.count = 1          // can't assign to field of non-sendable object
      order
    end
```

It compiles now. You can also assign to a field of an `iso` object from outside the block.

## Fix release builds rejecting `\noalloc\` methods that don't allocate

A release build checks that a `\noalloc\` method doesn't allocate, and neither does what it calls. If a call went through a trait, an interface, a union or an intersection, `ponyc` decided before optimization which methods could allocate, and it was often wrong. In this program, the number in the call has to be put in a box, but the optimizer removes the box:

```pony
trait val V1
trait val V2
primitive K2 is V2

trait A
  fun \noalloc\ @m[Z: V1](a: U128): U32

trait B
  fun @m[Z: V2](a: U128): U32

class C is (A & B)
  new create() => None
  fun \noalloc\ @m[Z: Any val](a: (U128 | None)): U32 =>
    match a | let n: U128 => n.u32() else 0 end

class D is (A & B)
  new create() => None
  fun \noalloc\ @m[Z: Any val](a: (U128 | None)): U32 =>
    match a | let n: U128 => n.u32() else 1 end

primitive P
  fun \noalloc\ f(x: (A & B), n: U128): U32 => g[(A & B)](x, n)
  fun g[X: B ref](x: X, n: U128): U32 => x.m[K2](n)

actor Main
  new create(env: Env) =>
    env.out.print(P.f(C, 1).string())
    env.out.print(P.f(D, 1).string())
```

The check now looks into each method that such a call can run, after optimization. These also compile now:

- A call that leaves out an argument, if the default arguments that can run don't allocate. Before, a method that isn't `\noalloc\` itself could only use some simple ones.
- A call that takes a tuple out of an object, if none of its elements needs a box.
- A method that isn't `\noalloc\` and calls a method of a `\noalloc\` trait, although the call has to put a number in a box.

If a method that the call can run does allocate, the error names it, as in `performs a heap allocation in 'C$box_m_Qo', which a virtual call can run`.

With `--thin-lto`, the check looks into each method that the call could run before LTO. So it can report a method that a call never runs, if only LTO can find that out ([#8988](https://github.com/ponylang/ponyc/issues/8988)).

## Infer the capability of a lambda from a viewpoint-adapted type

If you leave out the capability of a lambda, the compiler takes it from the type that the context expects. If that type depended on the receiver, as `this->({(U64): U64} ref)` does, the compiler used `ref`, which doesn't fit for every receiver:

```pony
class Counter
  fun next(): this->({(U64): U64} ref) =>
    {(x) => x + 1}
```

This was an error, although each caller can use a new lambda here. The lambda now gets the most general capability that fits. The same goes for a type parameter in place of `this`, as in `A->({(U64): U64} ref)`, and for a partial application such as `this~add()`.

## Fix `pony_bench` reporting processor cycles as nanoseconds

On x86, `pony_bench` measured synchronous benchmarks in processor cycles, but reported the results as nanoseconds. On a processor whose cycle counter runs at 3.8 GHz, a benchmark that takes 10,000 nanoseconds was reported with 38,000. You couldn't compare the results with those of an asynchronous benchmark, or with those from another computer. `max_sample_time` in `BenchConfig` was also in cycles, so samples ended too early.

Both are now in nanoseconds. On x86, results of synchronous benchmarks from earlier versions aren't comparable with the new ones, and running a benchmark takes longer, because the samples are as long as they should be.

## Fix a new TCP connection taking over the socket of the one it replaces

An actor can close its TCP connection and open another one right away. If the server hadn't closed the old connection yet, the new connection could take the old socket for its own. Then it was connected, but nothing arrived at the server. The program could also stop with `Unreachable code reached`, or never end.

The new connection now closes the old socket as soon as something happens on it. Data that you sent on the old connection and that wasn't delivered by then is lost. If you need it to arrive, wait for `_on_closed()` before you open the new connection.

An actor that replaced its `TCPListener` kept the program from ending, and one that replaced its UDP socket could stop it with the same error. Both are fixed too.

## Reject more patterns that can never match in generic code

`ponyc` reports a pattern that can never match, but it missed some in generic code. It didn't compare the capability that a method needs for its receiver. In this program, `f` of `C` needs a `ref`, and `f` of `HasF` only has a `box`. So a `C[A]` is never a `HasF[A]`, whatever `A` is:

```pony
interface HasF[X]
  fun f(x: X)

class C[A]
  fun ref f(x: A) => None

class Example[A]
  fun g(c: C[A]) =>
    match c
    | let i: HasF[A] box => None
    end
```

It also missed a type argument with another capability, when that type argument has a type parameter in it. A `Pair[A, Box[A] iso]` is never a `Pair[U8, Box[U8] val]`:

```pony
class Box[X]
class Pair[X, Y]

class Example[A]
  fun f(p: Pair[A, Box[A] iso]) =>
    match p
    | let q: Pair[U8, Box[U8] val] => None
    end
```

Both now fail with "this pattern can never match". The case was never chosen when the program ran, so you can remove it.

## Fix `VariableSize` rejecting some data that isn't aligned to bytes

With `VariableSize` in `binary_codec`, `decode` could return `MalformedData` for correct data if the body didn't start at a byte boundary. That happened with `Many` in the body if its elements are smaller than a byte, for example `Many[U8](BitsU8(4))`. `Many` also read the bits after the body that are in the same byte.

## Fix a `.>` chain on a field allowing a `val` to be changed

A `.>` call gives back its receiver. If the receiver was a field with an `iso` or `trn` type, the call always gave it back with the type of the field. The method could use one of its arguments to move the object out of the field and into a `val` while it ran. The program then had a `val` and a mutable reference to the same object:

```pony
class X
  var n: U64 = 0
  fun tag steal(m: Main ref) => m.steal()

actor Main
  var _a: X iso = recover iso X end
  var _v: (X val | None) = None

  fun ref steal() => _v = (_a = recover iso X end)

  new create(env: Env) =>
    // Changes the object that is now in _v.
    _a.>steal(this).n = 5
```

A `.>` call on such a field now gives an alias of the field (a `tag` for an `iso`, a `box` for a `trn`) if you pass it an argument that isn't safe to write into the receiver. The example above is now an error. For an `iso` field, the safe arguments are the sendable ones: `iso`, `val` and `tag`. For a `trn` field, a new or consumed `trn` is safe too. The same rule applies when the receiver is another expression that gives an `iso` or a `trn` without `^`, such as an element of a tuple.

Most chains don't change. A chain with only safe arguments, such as `_buf.>append("a").>append("b")`, still gives the type of the field. A chain on a local variable, a parameter or `this` keeps its type whatever you pass to it. Nothing changes for a chain on a new or consumed object.

The compiler goes by the types of the arguments, not by what the method does with them. So this also rejects some chains that don't move the object. If you get an error for one of those, use separate statements:

```pony
// Before
_a.>update(this).n = 5

// After
_a.update(this)
_a.n = 5
```

## Require a method of your own if you inherit it both with and without a body

A type can get the same method from two traits or interfaces, with a body from one and without a body from the other. The type used that body, and nothing told you about it. That's wrong if a trait leaves out the body on purpose:

```pony
trait Named
  fun name(): String => "unknown"

trait MustHaveName is Named
  fun name(): String

trait Tagged is Named

class Dog is (MustHaveName & Tagged)
```

`MustHaveName` requires each class to have its own `name()`. But `Dog` got the one from `Named` through `Tagged`, and no error said that `Dog` has no name of its own. If you only used `MustHaveName`, there was an error.

Now a class, actor, primitive or struct that gets both has to write the method itself, also if the two traits have nothing to do with each other. If it doesn't, the error is `method 'name' is provided both with and without a body, local disambiguation required`.

The same goes for a method with `iftype` specializations in one trait, if another trait declares the method without them. That error says that the `provided types have different iftype specializations of method`, and a trait or an interface that gets both has it too.

To fix the error, write the method in the type. If you don't need one of the two traits, you can also remove it from the list. In this program, `HasGreeting` is an interface, so `Host` still is one without listing it:

Before:

```pony
trait Greeter
  fun greeting(): String => "Hello"

interface HasGreeting
  fun greeting(): String

class Host is (Greeter & HasGreeting)
```

After:

```pony
trait Greeter
  fun greeting(): String => "Hello"

interface HasGreeting
  fun greeting(): String

class Host is Greeter
```

With a trait in place of the interface, `Host` needs both in its list and its own `greeting()`:

```pony
class Host is (Greeter & MustGreet)
  fun greeting(): String => "Hi"
```

A type can still get a method in more than one way if it's written in one place only. It can also still get it from several traits if none of them has a body for it.

## Fix valid matches rejected when a constraint combines a union with a capability set

`ponyc` rejected a safe match on a type parameter when its constraint combines a union whose members have different capabilities with a trait or an interface that has a capability set, such as `#any`:

```pony
trait T1
trait T3
class B is T3
class AB is (T1 & T3)

primitive P
  fun f[X: (B val | AB ref), W: (X & T3 #any)](w: W) =>
    match w
    | let y: T1 ref => None
    end
```

A `W` is a `B val` or an `AB ref`. Only an `AB` is a `T1`, and it is always a `ref`, but the match failed with "this capture violates capabilities". It compiles now.

