## Fix compiler crashes and wrong errors for viewpoints that involve an intersection type

A method's result type such as `this->S` depends on the type of the receiver. In generic code, two kinds of valid programs didn't compile.

The first kind has an intersection as the type argument, and `this->S` inside a type alias. Reading a field of the result crashed the compiler, and calling a constructor on it gave an error:

```pony
class S
  let v: String
  new create() => v = "new"

type V[X: Any #any] is X!

interface M
  fun box s(): V[this->S ref]

class C
  let _s: S = S
  fun box s(): V[this->S ref] => _s

primitive P
  fun h[T: M #read](x: T): String => x.s().v

actor Main
  new create(env: Env) =>
    env.out.print(P.h[(M ref & Any ref)](C))
```

The second kind has an intersection in the result type, and a union of types with different capabilities as the type argument. The compiler couldn't find the methods of any member of the intersection but the first:

```pony
trait T1
  fun a(): String => "a"

trait T2
  fun b(): String => "b"

class Both is (T1 & T2)

interface M
  fun box both(): this->(T1 ref & T2 ref)

class C
  let _b: Both = Both
  fun box both(): this->(T1 ref & T2 ref) => _b

primitive P
  fun f[T: M #read](x: T): String => x.both().a() + x.both().b()

actor Main
  new create(env: Env) =>
    env.out.print(P.f[(M ref | M val)](C))
```

Both programs now compile.
