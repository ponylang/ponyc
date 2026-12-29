## Fix valid actor literals rejected when a field initialiser consumes a variable next to a local with the same name

A field initialiser of an actor literal can consume a variable from outside the literal. If the initialiser also declared a local with that name, `ponyc` rejected the program, even if the local wasn't visible where the variable is consumed. Here, the `n` that the `for` declares is only visible in its body:

```pony
class Numbers
  fun ref values(): Iterator[U8] ref => [as U8: 1].values()

actor Main
  new create(env: Env) =>
    let n: Numbers iso = Numbers
    object
      let last: U8 =
        (var l: U8 = 0; for n in (consume ref n).values() do l = n end; l)
      be apply() => None
    end
```

The error was "can't reuse name 'n'". Now the program compiles. The same goes for a `with`, and for a local that's declared in parentheses, like `(let n: U8 = 1; n)`.

The error for some lambdas is a different one now, too. A lambda that uses a variable from outside can't declare a local with the same name. For a lambda inside another lambda, `for n in n.values()` used to give "cannot capture "n", variable not defined". Now it's "can't reuse name 'n'", the same as for a lambda that isn't inside another one.
