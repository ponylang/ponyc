## Fix wrong errors, crashes and slow compiles in match checks

When a class provided an interface, and the interface provided a trait, ponyc treated the class as something that could match the trait. It can't, because an interface is never a subtype of a trait. That gave you an error for a valid match:

```pony
trait T
interface I is T
class C is I
class D is T

primitive P
  fun apply(x: (C val | D ref)) =>
    match x
    | let t: T ref => None
    end
```

A `C` can't match `T ref`, but the compiler rejected the match because it would need to tell a `val` from a `ref` at run time. This now compiles.

ponyc also accepts some matches that it rejected because of a case with a guard. That error means that a later case could take the same object with another capability. ponyc gave it for some types that can never be the type of one object.

ponyc also finds more patterns that can never match, and those are errors now. With the types above, this compiled, and the `T` case never ran:

```pony
primitive Q
  fun apply(x: (C val | None)) =>
    match x
    | let t: T val => None
    | None => None
    end
```

Remove the pattern that can never match:

```pony
primitive Q
  fun apply(x: (C val | None)) =>
    match x
    | None => None
    end
```

You also get this error for three other kinds of patterns:

* An interface that a class would fit if one of its methods had another receiver capability, such as `fun ref f()` in the class and `fun f()` in the interface. If the class or the interface has a type parameter in its type arguments, ponyc still accepts such a pattern.
* An interface that a class would fit if a type argument in a method's signature had another capability. For example, a `fun f(): Array[String ref] ref` never fits a `fun f(): Array[String box] ref`.
* A generic type whose type arguments can never be the ones of the matched value. For example, a `Box[(Named & Aged)]` is never a `Box[Both[A]]` for a class `Both`.

ponyc also finds more unsafe matches where you define a generic method. In this program, only the `^` in `K` keeps a `K[A]` from being an `I[C iso]`, and that `^` doesn't exist at run time:

```pony
class C
class G[X]
interface I[X]
  fun f(): G[X] val
class K[A]
  fun f(): G[C iso^] val => recover val G[C iso^] end

primitive R
  fun apply[A](x: (K[A] | None)) =>
    match x
    | let i: I[C iso] => None
    end
```

Before, this compiled, and the case with `I[C iso]` never ran. Now it's an error. Write the type argument the same way in both places:

```pony
class K[A]
  fun f(): G[C iso] val => recover val G[C iso] end
```

ponyc also no longer crashes when it checks a match on a type with a recursive type alias in a type argument, such as `Box[J]` with `type J is (None | Array[J])`, and no longer takes exponential time to check some matches on types with many type parameters.
