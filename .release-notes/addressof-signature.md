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
