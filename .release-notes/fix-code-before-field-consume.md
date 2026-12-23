## Fix false errors for code that runs before a field's `consume`

An assignment can consume a field and assign it again, as in `f = g(consume f)`. Code that runs after the `consume` can't use the field, or call a method that could use it, until the assignment writes the field. `ponyc` applied these rules to the whole right side of the assignment. So it rejected these kinds of code, or crashed: code that runs before the `consume`, code on a path that doesn't run the `consume`, and code in a clause that can't run. These programs now compile:

```pony
class iso C
  fun box m(): USize => 0

primitive Take
  fun apply(n: USize, c: C iso): C iso^ => consume c
  fun one(c: C iso): C iso^ => consume c
  fun drop(c: C iso) => None

interface Sized
  fun size(): USize

class Holder
  var f: C iso = recover C end

  fun box peek(): USize => digestof f

  fun ref before(s: Sized) =>
    f = Take(digestof f, consume f)
    f = Take(f.m(), consume f)
    f = Take(peek(), consume f)
    f = Take(s.size(), consume f)

  fun ref either(b: Bool) =>
    f = if b then Take.one(consume f) else Take.one(consume f) end

  fun ref unused_condition() =>
    f = (
      Take.drop(consume f)
      repeat break until peek() == 0 end
      recover C end)
```

The body of the loop in `unused_condition` always leaves the loop, so its `until` condition can't run.

`ponyc` also checked the default value of a parameter when the call passes a value of its own. The default doesn't run then, so it no longer causes an error or a crash.

The type arguments can exclude a branch of an `iftype`. In a default value, or in a method that a type takes from a generic trait, code in that branch no longer causes an error or a crash. `ponyc` still checks both branches in three cases. The first is a call that omits an argument, if its receiver is a union or a type parameter constrained by a union, an intersection, a trait or an interface, or if the method has `iftype` specializations. The second is a condition that contains `this->`. The third is a condition that still contains a type parameter, for example as one type of a tuple, even if no type argument for it can make the condition true.

When a call on a union omits the argument, `ponyc` now checks the default of every type in the union. Before, it checked the default of only one of them, and the order of the types decided which one. The same goes for a type parameter whose constraint is a union. So this program, with `C` and `Take` as above, compiled. It is now an error, because the default in `Resets` writes a field that can be the consumed one:

```pony
primitive Reset
  fun apply(h: Holder): U8 => h.f = recover C end; 0

class Plain
  fun go(x: U8 = 0) => None

class Resets
  fun go(x: U8 = Reset(Holder)) => None

class Holder
  var f: C iso = recover C end

  fun ref call(d: (Plain | Resets)) =>
    f = (Take.drop(consume f); d.go(); recover C end)
```

To fix it, pass the argument:

```pony
  fun ref call(d: (Plain | Resets)) =>
    f = (Take.drop(consume f); d.go(0); recover C end)
```

The errors for code that uses the field after the `consume`, such as "Cannot reference consumed field or a field of the same type after consume or in any function called", now name the field in their Info line: "'f' is consumed here". Before, the line said "field consumed here". `ponyc` now reports each such place in the assignment. Before, it reported only the first one. In a called method, it still reports only the first place for each consumed field.
