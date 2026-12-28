## Fix lambdas not getting their types from a union with a type that they can't be

If you leave out the types of a lambda's parameters, `ponyc` takes them from the type that the lambda is assigned to. For a union, `ponyc` rules out the members that the lambda can't be. But it didn't rule out a member that isn't partial when the lambda is partial. It also didn't rule out an interface whose method has another name than the lambda's. Both lambdas in this program gave the error "a lambda parameter must specify a type or be inferable from context":

```pony
interface val Named
  fun named(x: String): String

actor Main
  new create(env: Env) =>
    let f: ({(String): String} val | {(U8): U8 ?} val) =
      {(x) ? => if x == 0 then error else x end}
    let g: (Named | {(U8): U8} val) = {(x) => x + 1}
```

A partial lambda can never be a `{(String): String} val`, and a lambda without a name can never be a `Named`. So `x` is a `U8` in both, and the program compiles.
