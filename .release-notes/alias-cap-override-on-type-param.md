## Reject capability overrides on type aliases to type parameters

A capability written where you use a type alias is a capability override, such as `Id[A] tag` with `type Id[X] is X`. Such an override can apply to a type parameter. `ponyc` accepted that. It type-checked generic code with the written capability, but the code ran with the type argument's capability. So code could mutate a `val` object, read fields through a `tag`, or send a `ref` to another actor.

`ponyc` now rejects a capability override on a use of a type alias when the capability would apply to a type parameter. The error covers an alias whose body is a type parameter, a union or intersection with a type parameter member, a type parameter on the right side of an arrow, and the same positions in nested aliases. The error is `can't specify a capability for an alias to a type parameter`. A `^` or `!` with no capability, such as `Id[A]^` or `Id[A]!`, is still allowed. So is a capability that applies to a class, actor, or other named type, such as `Id[Foo ref] val`, or `Bx[A] val` with `type Bx[X] is Box[X]`, where the capability applies to `Box`.

`ponyc` also rejects a capability override inside a type alias definition, such as `type V[X] is Id[X] val`, even if you only use `V` with types that aren't type parameters. Write the capability where you use the alias instead, such as `V[Foo ref] val` with `type V[X] is Id[X]`.

If the type parameter's constraint already gives it the capability, such as `Id[A] val` with `A: Any val`, delete the override. Otherwise, if a generic type or method no longer compiles, put the capability in the type parameter's constraint instead:

Before:

```pony
type Id[X] is X

trait T1[P: Any tag]

class C[A: Any #any] is T1[Id[A] tag]
```

After:

```pony
trait T1[P: Any tag]

class C[A: Any tag] is T1[A]
```
