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
