## Fix slow compilation of code that uses type aliases that repeat

A type alias can use another alias more than once, and that alias can do the same with the next one:

```pony
trait T1
trait T2

type A0 is (T1 val & T2 val)
type A1 is (A0 & A0)
type A2 is (A1 & A1)
// and so on

class X
  fun f(x: (A2 | None)) =>
    match x
    | let b: A2 => None
    end
```

The time to compile many uses of types like these doubled, or worse, with each level of aliases: a `match`, a method call, a field, a `recover` expression, a viewpoint such as `box->A2`, an `iftype` guard, and a class or an object literal that provides such a type. With 20 levels, a field of such a type could take many minutes. With 40 levels, each of them now takes about a second.

When aliases repeat very often inside an intersection, a partial application that leaves out an argument can now use another member's method. If that method has a default for the argument too, there's no error, and you get another value. If it has none, calling the result without the argument is an error. This can only happen when the members have different versions of the same method, and the partial application is on a field or a viewpoint of that type:

```pony
trait M1
  fun q(a: I32 = 1): I32
trait M2
  fun q(a: String): I32
trait M3
  fun q(a: (I32 | None) = 2): I32

type B0 is (M2 & M3)
type B1 is (B0 & B0)
// and so on

type Outer is (M1 & B9)

class F
  let o: Outer
  new create(o': Outer) => o = o'

  // This passed 1, the default of M1. Now it passes 2, the default of M3.
  fun f(): I32 => o~q()()
```

To choose the value, pass the argument, `o~q(1)()`. You can also take the repeats out of the alias. `type Outer is (M1 & B0)` is the same type. In this example, the change starts with `B6`.

When aliases repeat very often inside a type, `ponyc` and the language server can now show that type as one list of members, where they used to show the same members many times. An error about a field of type `A8` repeated `T1 val & T2 val` until the message was cut off. Now it says `(T1 val & T2 val)`. The list can have a member of an intersection twice, and an alias to a single type can keep its name. In some errors, the list replaces the names of the aliases.

Some of these types can still be slow. In these examples, `X0` is the level below, and `E` and `I` are other types.

- Aliases that are nested in tuples.
- Aliases that repeat and also refer to themselves through the type argument of a class, when you use them through a viewpoint such as `this->A2`.
- Aliases that put a union in an intersection, like `type X1 is (X0 & (X0 | E ref))`. As a constraint, this affects checking a type argument against the constraint, an `iftype` guard on an inherited method, partial application, `==`, a call with a named argument, and a class with a type parameter that has the constraint. A field or a parameter can't have such a type, but the error for one can take a long time.
- Generic aliases that use the level below with different type arguments, like `type X1[A: Any val] is (X0[(A & E)] & X0[(A & I)])`.
- Aliases that also use the level below through a viewpoint, like `type X1 is (X0 | box->X0)`.
- Aliases that also use the level below as the type argument of a class or a trait, like `type X1 is (X0 & P[X0] val)`.
- Aliases like `type X1 is (X0 | (X0 & I ref))`, when you use them through a viewpoint, or put a `^` or a `!` on them, as in `type X1 is (X0^ | (X0 & I ref))`. Declaring the aliases can be enough, most of all with a `^` or a `!`. If `X0` is a union, a field or a parameter can't have such a type, but the error for one can take a long time.
