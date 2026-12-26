## Fix compiler crash on an error inside a parenthesised `match` pattern

The compiler crashed without an error message if there was an error in a pattern with more than one expression in parentheses, and the last one was `true`, `false`, `_`, or a primitive such as `None`:

```pony
match b
| (env.oot.print("x"); true) => None
end
```

It now reports the error, here that `Env` has no `oot`.
