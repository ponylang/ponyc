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
