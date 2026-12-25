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
