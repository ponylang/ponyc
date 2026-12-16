## Evaluate `with` initialisers left to right

When a `with` block had more than one initialiser, those expressions ran right to left instead of left to right, and the compiler checked consumed and undefined variables in that same reversed order.

Initialiser expressions in a `with` block now run left to right, in the order they are written, and the compiler checks them in that same order. Calls to `dispose()` on block exit still run in reverse written order.

For example, in this program:

```pony
class D
  let _out: OutStream
  let _n: String

  new create(out: OutStream, n: String) =>
    _out = out
    _n = n
    _out.print("make " + _n)

  fun dispose() =>
    _out.print("dispose " + _n)

actor Main
  new create(env: Env) =>
    with a = D(env.out, "1"), b = D(env.out, "2"), c = D(env.out, "3") do
      env.out.print("body")
    end
```

Previously, this printed `make 3`, `make 2`, `make 1`, `body`, `dispose 3`, `dispose 2`, `dispose 1`. It now prints `make 1`, `make 2`, `make 3`, `body`, `dispose 3`, `dispose 2`, `dispose 1`.

Code that relied on reverse order for runtime side effects still compiles and now runs left to right. Code that relied on reverse order for compile-time variable checks, such as consuming a variable in an earlier initialiser and reading it in a later one, now fails to compile:

```pony
// Previously compiled, now fails to compile:
with a = take(consume x), b = peek(x) do
  None
end

// Reorder the bindings so the read comes before the consume:
with b = peek(x), a = take(consume x) do
  None
end
```

Reordering `with` bindings also reverses their `dispose()` order. When the original disposal order matters, evaluate the expression that must run first into a `let` before the `with` block instead of swapping bindings:

```pony
let b' = peek(x)
with a = take(consume x), b = b' do
  None
end
```
