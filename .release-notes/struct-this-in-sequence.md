## Fix a rejected `struct` that inherits a method with `this` at the end of a sequence

A `struct` can inherit a method from a trait if the method uses `this` only to call something on it or to compare it. `ponyc` rejected the `struct` if `this` was the last expression in parentheses, as in `(noop(); this).m()`, although `(this).m()` is the same kind of use. It now accepts that.
