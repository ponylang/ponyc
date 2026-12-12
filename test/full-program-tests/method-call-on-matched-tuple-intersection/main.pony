// The tuple member of each pattern's type has no methods, so name() resolves
// on Named val alone, whether the tuple is written out or comes through an
// alias. The patterns never match at run time.

type Pair is (U8, U8)

interface Named
  fun name(): String

actor Main
  new create(env: Env) =>
    let a: Any val = (U8(1), U8(2))
    match a
    | let y: ((U8, U8) & Named val) => env.out.print(y.name())
    | let y: (Pair & Named val) => env.out.print(y.name())
    end
