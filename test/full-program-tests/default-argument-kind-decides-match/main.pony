// A class is an interface only if its method has a default argument of the same
// kind wherever the interface's method has one. A match, an `as` and an iftype
// follow the same rule as the type checker.

interface _Greeter
  fun greet(name: String = "you"): String

interface _Located
  fun where_from(l: SourceLoc = __loc): String

class _WithDefault
  new create() => None
  fun greet(name: String = "me"): String => name
  fun where_from(l: SourceLoc = __loc): String => l.type_name()

class _WithoutDefault
  new create() => None
  fun greet(name: String): String => name
  fun where_from(l: SourceLoc): String => l.type_name()

primitive _Is[A: Any #any]
  fun greeter(): String => iftype A <: _Greeter #any then "yes" else "no" end

actor Main
  new create(env: Env) =>
    for x in [as Any ref: _WithDefault; _WithoutDefault].values() do
      match x
      | let g: _Greeter => env.out.print("greeter " + g.greet())
      else
        env.out.print("not a greeter")
      end

      try
        env.out.print("located " + (x as _Located).where_from())
      else
        env.out.print("not located")
      end
    end

    env.out.print(_Is[_WithDefault].greeter())
    env.out.print(_Is[_WithoutDefault].greeter())
