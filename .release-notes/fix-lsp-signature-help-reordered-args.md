## Fix pony-lsp signature help missing on reordered named arguments

When you passed `where` arguments in a different order than the method declares them, pony-lsp showed no signature help for some of them. For example, there was no signature help with the cursor on `2`:

```pony
primitive Adder
  fun add(a: U32, b: U32): U32 => a + b

actor Main
  new create(env: Env) =>
    let sum = Adder.add(where b = 2, a = 1)
```

Signature help was also missing on the left side of a first argument that uses `is`, `isnt`, `as` or `=`, such as `x` in `f(x is None, 1)`, and could be missing on a `where` argument when you left out an earlier argument that has a default value.

pony-lsp now shows the signature in all of these places and highlights the right parameter.
