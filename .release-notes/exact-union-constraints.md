## Fix unions in constraints and `iftype` conditions losing members

`ponyc` simplifies a union by removing a member that is a subtype of another member, so `(C ref | C box)` becomes `C box`. It also did that in the constraint of a type parameter and in an `iftype` condition or guard. Those compare capabilities exactly, and `C ref` doesn't fit `C box` there. So `ponyc` rejected valid type arguments, and an `iftype` took the wrong branch:

```pony
class C

primitive P[A: (C ref | C box)]
  fun apply(): String =>
    iftype A <: (C ref | C box) then "yes" else "no" end

actor Main
  new create(env: Env) =>
    // Was an error: type argument is outside its constraint. Now prints "yes".
    env.out.print(P[C ref]())
```

`ponyc` now keeps each member that admits a type the others don't. The members don't need written capabilities: `(Stringable | U8)` now accepts `U8`. This only applies to a union that you write out in the constraint, condition or guard. A type alias of `(C ref | C box)` is still `C box`, also as a constraint.

This also fixes a soundness bug. In a method with a guard such as `iftype A <: C ref or A <: C box`, `ponyc` treated `A` as `C box` alone, and a program could use that to modify a `val`.

Some programs no longer compile, because with a constraint of `(C ref | C box)`, `A` can now be `C ref`. You can't:

- return a `C box` as an `A`, or capture one as an `A` in a `match`
- pass `A` on as a type argument where the constraint is `C box`
- implement a method that has this constraint, or an `iftype` guard with this union, with one that has `C box` there
- leave out the type argument when you pass a new object and both `C ref` and `C val` are members, as with `(C ref | C val | C box)`

If you want `A` to be `C box` only, write that.

`ponyc` also checks an `A` against the union as a whole now, and rejects some code that is fine for each member:

- reading a field through an `A`
- returning a new `C` as an `A`
- passing `A` on where the constraint is `C #read`
- calling a method such as `values()` on `(Array[U8] ref | Array[U8] box)`, where neither result type is a subtype of the other
- passing an argument by a name that only one member's method uses
- calling a `fun box` method on `(C trn | C box)`

The first four work with a capability set, which also admits `C val`. You can only use one in the constraint of a type parameter:

```pony
class C
  let n: U32 = 7

// Before
primitive Q[A: (C ref | C box)]
  fun f(x: A): U32 => x.n

// After
primitive Q[A: C #read]
  fun f(x: A): U32 => x.n
```

Test `C ref` before `(C ref | C box)`. A `C ref` now takes the first of two `iftype` branches that test them, without an error. As guards of a method, the second one is an error, because it can't be reached.

If you leave out the type argument, `ponyc` can infer a different one. For `(C ref | C box)` and a `C ref`, it inferred `C box` and now infers `C ref`. If the code around the call needs `C box`, for example to get an `Array[C box]`, write the type argument.

If the members' methods have different default arguments, a call that leaves out the argument uses the default of the first member. For `(K ref | I box)`, that was `I`'s default and is now `K`'s. There is no error for this.
