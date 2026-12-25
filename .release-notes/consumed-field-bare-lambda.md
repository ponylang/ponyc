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
