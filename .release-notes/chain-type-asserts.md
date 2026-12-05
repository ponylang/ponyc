## Fix compiler crashes on method chaining with `iso` and `trn` receivers

Two kinds of valid `.>` method chains crashed `ponyc`.

- A chain on an alias of an `iso` or `trn` value, such as `let y = x; y.>f()`, or a chain on the result of another chain, such as `(consume x).>h().>f()`.
- Chaining a `box` method that isn't auto-recovered, because it takes a `ref` argument, on a `trn` receiver, such as `x.>f(r)`, or on an intersection with an `iso` or `trn` member.

These now compile, and the chain's result keeps the receiver's type.
