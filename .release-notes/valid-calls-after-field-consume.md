## Fix valid calls rejected after a field's `consume`

After you consume a field, and until you assign it again, you can't call a method that could use the field. `ponyc` didn't use the type arguments of the call when it looked for that, so it rejected valid programs or crashed. This program crashed it:

```pony
class iso K

primitive Sink
  fun apply(k: K iso) => None

primitive D
  fun f[A](c: C) =>
    iftype A <: String val then c.a = K end

class C
  var a: K iso = K

  fun ref run() =>
    a = (Sink(consume a); D.f[U8](this); K)
```

`D.f[U8]` never writes `a`, because `U8` isn't a `String`. Now it compiles.

`ponyc` also rejected a call of a generic method that calls a method on a value of its type parameter, if the type parameter's constraint is a trait or an interface. Now this is valid if the type argument is a class, an actor or a primitive. With `K`, `Sink` and `C` as above, this is valid:

```pony
interface val Named
  fun name(): String

class val Dog
  fun name(): String => "dog"

primitive Name
  fun apply[A: Named val](a: A): String => a.name()

class Owner
  var a: K iso = K

  fun ref run() =>
    a = (Sink(consume a); Name[Dog](Dog); K)
```

`ponyc` can't always tell that a branch of an `iftype`, or a specialization of a method, can't run. It can if the condition compares two different concrete types, such as `U8` and `String`. It can still give you an error if the condition is about a trait, an interface, an intersection, a capability or the type arguments of a type, if it compares a tuple with another kind of type, or if the type argument is a type parameter of the calling code. In a method's body, it doesn't always leave out the `else` of a condition that always holds. It also doesn't leave out the condition of a `repeat` loop whose body leaves the loop only for some type arguments.
