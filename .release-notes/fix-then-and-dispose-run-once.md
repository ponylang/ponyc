## Fix `then` clauses and `dispose()` running the wrong number of times on an error

A `try`'s `then` clause must run exactly once however the `try` ends, and an error in a `with` body must call `dispose()` exactly once. On some error paths the generated code got this wrong:

- An error in a `then` clause, whether the `try` body finished or a `return`, `break` or `continue` left it, went to the same `try`'s `else` clause, so the `then` clause ran twice. Code in the `then` clause could use a value it had already given away.
- A partial call that failed in an `else` clause skipped the `then` clause.
- An error that left several `try`s through their `else` clauses ran only the innermost `then` clause.
- An `error` or a failed `as` in a `with` body called `dispose()` twice.

Now each error runs every `then` clause and `dispose()` it leaves exactly once, and an error in a `then` clause goes to the enclosing `try`.
