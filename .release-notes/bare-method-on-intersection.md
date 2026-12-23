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
