## Only accept a tuple as `Any` when each of its elements is

A tuple is now a subtype of `Any`, or of another interface with no methods, only when each of its elements is a subtype of that interface on its own. Before, the compiler checked only the tuple's capability and accepted any elements. A struct, a bare lambda, a `\nosupertype\` type and an unconstrained type parameter are not subtypes of `Any` on their own, but a tuple that held one was accepted as a subtype of `Any`.

That caused crashes. Matching a tuple with a bare lambda element out of `Any val` segfaulted. Sending a tuple with a struct element to an `Any val` parameter hung, or segfaulted in the garbage collector. A tuple pattern with a `\nosupertype\` element, matched against `Any`, made `ponyc` abort with an assertion failure. That pattern now gets "this pattern can never match".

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
