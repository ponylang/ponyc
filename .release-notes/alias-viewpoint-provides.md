## Fix errors and crashes when a provides list names an alias with a viewpoint

A type alias in a provides list can stand for a trait or an interface with a viewpoint, such as `L->Base`. When you gave that alias a type parameter with the constraint `A #read`, `ponyc` failed with "invalid provides type". When the constraint was `A val` or `A box`, or when the alias was for `box->Base`, `ponyc` crashed if the program used the type as a `Base`. All of these now compile, as `A ref` already did:

```pony
class A

trait Base
  fun get(): U8

type View[L: A #read] is L->Base

class Sub[T: A #read] is View[T]
  fun get(): U8 => 1

primitive Get
  fun apply(base: Base box): U8 => base.get()

actor Main
  new create(env: Env) =>
    env.out.print(Get(Sub[A]).string())
```
