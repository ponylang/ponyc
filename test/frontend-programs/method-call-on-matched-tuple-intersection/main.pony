// The tuple member of y's type has no methods, so name() resolves on Named,
// and passing its result to print needs no recovery through the tuple. The
// pattern never matches at run time.

interface Named
  fun name(): String

actor Main
  new create(env: Env) =>
    let a: Any val = (U8(1), U8(2))
    match a
    | let y: ((U8, U8) & Named val) => env.out.print(y.name())
    end
