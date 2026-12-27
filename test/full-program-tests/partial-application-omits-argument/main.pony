// A call of a partial application's lambda that omits an argument runs the
// default argument of the method that runs, whatever the type of the receiver
// is and in whatever order its members are. Each value is the default argument
// of the object's class, or `given` where the program writes the argument.

trait _Named
  fun name(prefix: String, x: String = "trait"): String

interface _Other
  fun name(prefix: String, x: String = "interface"): String

class _A is _Named
  new create() => None
  fun name(prefix: String, x: String = "A"): String => prefix + x

class _B is _Named
  new create() => None
  fun name(prefix: String, x: String = "B"): String => prefix + x

// The default argument uses the class's type parameter.
class _Generic[A: (String | U8)] is _Named
  new create() => None
  fun name(prefix: String, x: String = iftype A <: U8 then "U8" else "S" end)
    : String => prefix + x

interface _Apply
  fun box apply(prefix: String, x: String = "apply"): String

primitive _Call
  fun of_param[T: _Named #read](x: T): String => (x~name())("param ")
  fun through(f: _Apply): String => f("through ")

actor Main
  new create(env: Env) =>
    for t in [as _Named: _A; _B; _Generic[U8]; _Generic[String]].values() do
      let l = t~name()
      env.out.print(l("direct ") + " " + _Call.through(l) + " "
        + (t~name("bound "))() + " "
        + (t~name(where x = "given"))("named ") + " "
        + l("written ", "given"))
    end
    env.out.print(_Call.of_param[_A](_A) + " " + _Call.of_param[_Named](_B)
      + " " + _Call.of_param[_Generic[U8]](_Generic[U8]))
    let ab: (_A | _B) = _B
    let ba: (_B | _A) = _B
    env.out.print((ab~name())("union ") + " " + (ba~name())("union "))
    let isect: (_Named & _Other) = _A
    let isect': (_Other & _Named) = _A
    env.out.print((isect~name())("intersection ") + " "
      + (isect'~name())("intersection "))
    env.out.print((_A~name())("known "))
