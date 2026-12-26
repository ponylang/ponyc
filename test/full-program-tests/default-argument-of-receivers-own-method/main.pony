// A call that omits an argument runs the default argument of the method that
// runs, whatever the type of the receiver is and in whatever order its members
// are. Each line names the class of the object, so each has that class's
// default. "gap" omits only the middle argument.

trait _Named
  fun name(x: String = "trait"): String
  fun gap(a: String, b: String = "trait", c: String = "trait"): String =>
    a + b + c

  // A default body calls the class's method.
  fun in_body(): String => name()

interface _Other
  fun name(x: String = "interface"): String

class _A is _Named
  new create() => None
  fun name(x: String = "A"): String => x
  fun gap(a: String, b: String = "A", c: String = "c"): String => a + b + c

class _B is _Named
  new create() => None
  fun name(x: String = "B"): String => x
  fun gap(a: String, b: String = "B", c: String = "c"): String => a + b + c

class _C is _Named
  new create() => None
  fun name(x: String = "C"): String => x

class _D is _Named
  new create() => None
  fun name(x: String = "D"): String => x

class _E is _Named
  new create() => None
  fun name(x: String = "E"): String => x

class _F is _Named
  new create() => None
  fun name(x: String = "F"): String => x

// A struct isn't a subtype of the traits that it provides, so no variable of
// type _Named can hold an _S. Only the inherited in_body calls its name here.
struct _S is _Named
  new create() => None
  fun name(x: String = "S"): String => x

// The default argument uses the class's type parameter.
class _Generic[A: (String | U8)] is _Named
  new create() => None
  fun name(x: String = iftype A <: U8 then "U8" else "String" end): String =>
    x

type _Alias is (_A | _B)

primitive _Call
  fun of_param[T: _Named #read](x: T): String => x.name()
  fun of_two[T: (_A #read | _B #read)](x: T): String => x.name()

class _Holder
  let field: _Named
  new create(x: _Named) => field = x
  fun of_field(): String => field.name()

actor Main
  new create(env: Env) =>
    let ab: (_A | _B) = _B
    let ba: (_B | _A) = _B
    env.out.print("union: " + ab.name() + " " + ba.name())
    let alias: _Alias = _B
    env.out.print("alias: " + alias.name())
    env.out.print("parameter: " + _Call.of_param[_A](_A) + " "
      + _Call.of_param[_Named](_B) + " " + _Call.of_two[_B](_B))
    let isect: (_Named & _Other) = _A
    let isect': (_Other & _Named) = _A
    env.out.print("intersection: " + isect.name() + " " + isect'.name())
    env.out.print("body: " + _A.in_body() + " " + _B.in_body() + " "
      + _S.in_body())
    env.out.print("field: " + _Holder(_B).of_field())
    env.out.print("generic: " + _Call.of_param[_Generic[U8]](_Generic[U8])
      + " " + _Call.of_param[_Named](_Generic[String]))
    env.out.print("gap: " + ab.gap("a" where c = "z") + " " + ab.gap("a"))

    // One call that runs the methods of six classes.
    env.out.write("trait:")
    for x in [as _Named: _A; _B; _C; _D; _E; _F].values() do
      env.out.write(" " + x.name())
    end
    env.out.print("")

    // A call with the argument still passes it.
    env.out.print("given: " + ab.name("x") + " " + isect.name("y"))
