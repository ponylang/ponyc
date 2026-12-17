## Fix definite assignment for uninitialised var locals in scopes with no normal exit

Previously, `ponyc` rejected an uninitialised `var` local with `Local variable ... is not assigned a value in all code paths` even when every `return`, `break`, `continue`, or `error` path leaving its scope assigned the variable. Conversely, `ponyc` accepted some invalid programs that left an uninitialised `var` local unassigned on a path leaving a scope with no normal exit, such as an `if` expression whose branches both return when its condition assigns the variable in only one branch.

`ponyc` now checks every reachable `return`, `break`, `continue`, or `error` path leaving the scope of an uninitialised `var` local when that scope has no normal exit, including assignments made in `try ... then` clauses that run along that path. Programs that assign the variable on every path leaving the scope now compile, and programs that leave the variable unassigned on any such path now fail to compile.

To fix affected code, assign the variable on every path that leaves its scope or give it an initialiser:

Before:

```pony
actor Main
  new create(env: Env) =>
    run(false)

  fun run(c: Bool): String =>
    var y: String
    if (if c then y = "a"; true else false end) then
      return "t"
    else
      return "e"
    end
```

After:

```pony
actor Main
  new create(env: Env) =>
    run(false)

  fun run(c: Bool): String =>
    var y: String = ""
    if (if c then y = "a"; true else false end) then
      return "t"
    else
      return "e"
    end
```
