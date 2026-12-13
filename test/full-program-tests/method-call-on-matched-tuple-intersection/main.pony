// A tuple has no methods, so name() resolves on the other members of each
// pattern's type, whether the tuple is written out, comes through an alias, or
// is a member of a union. Only the last pattern matches at run time.

type Pair is (U8, U8)

interface Named
  fun name(): String

class Foo
  fun name(): String => "foo"

actor Main
  new create(env: Env) =>
    let a: Any val = (U8(1), U8(2))
    match a
    | let y: ((U8, U8) & Named val) => env.out.print(y.name())
    | let y: (Pair & Named val) => env.out.print(y.name())
    end

    let f: Any val = Foo
    match f
    | let y: (((U8, U8) | Foo val) & Named val) => env.out.print(y.name())
    end
