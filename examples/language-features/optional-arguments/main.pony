actor Main
  new create(env: Env) =>
    // Both are a `_Greeter`.
    for greeter in [as _Greeter: _Formal; _Friendly].values() do
      env.out.print(greeter.greet("Pony"))
    end

    // If you know that it's a `_Friendly`, you can pass the second argument.
    env.out.print(_Friendly.greet("Pony", false))

    // A call on a union works if each member can do without the arguments that
    // the call leaves out.
    let either: (_Formal | _Friendly) =
      if env.args.size() > 1 then _Formal else _Friendly end
    env.out.print(either.greet("Pony"))
