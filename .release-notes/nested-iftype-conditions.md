## Fix valid nested `iftype` conditions on two type parameters being rejected

`ponyc` rejected an `iftype` inside another one if each condition had the other's type parameter on its right side:

```pony
trait T
class C is T

primitive P
  fun f[A: T #any, B: T #any](): String =>
    iftype A <: B then
      iftype B <: A then "same" else "narrower" end
    else
      "other"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[C val, C val]())
    env.out.print(P.f[C val, T val]())
```

The error was "type parameter constraint has no valid capability". The program compiles now, and prints `same` and `narrower`. The same goes for a method with one of the conditions as its guard and the other one in an `iftype` in its body, unless that `iftype` is in a lambda or an object literal.

If you also have a condition that compares one of the type parameters with a type, such as `iftype A <: C val`, put it around the other two. Inside of them, it can narrow only the type parameter that it names. In the program above, `iftype A <: C val` in the inner branch narrows `A` and not `B`.

`ponyc` also narrows `A` more exactly for a condition on `A^`. With `A: C #any`, `A` can only be a `C val` or a `C tag` in the branch of `iftype A^ <: C #send`. `ponyc` treated it as if it could be a `C iso` there too, so `let x: A = a` with an `a: A`, and `A` as a type argument for a `[B: C #share]` were errors. Both compile now.

Since no `C iso` gets there, `iftype A <: C iso then` inside of that branch is now the error "type parameter constraint has no valid capability", even if it has an `else`. It was already an error inside of `iftype A <: C #share then`. Some conditions on `A^` that no type argument can meet are this error on their own too, such as `iftype A^ <: C #any` with `A: C trn`. If you have an `iftype` like that, remove it and keep the code from its `else`.

Before:

```pony
  fun f[A: C #any](): U8 =>
    iftype A^ <: C #send then
      iftype A <: C iso then 1 else 2 end
    else
      3
    end
```

After:

```pony
  fun f[A: C #any](): U8 =>
    iftype A^ <: C #send then 2 else 3 end
```
