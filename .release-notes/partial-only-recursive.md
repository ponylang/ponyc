## Report more partial functions that can't raise an error

`ponyc` gives an error for a function marked with `?` if the only thing in it that could raise an error is a call to itself, because then nothing ever does. It missed that if every path through the function ends in a jump, such as a `return`, or if the function calls a method on the result of the call to itself:

```pony
primitive P
  fun f(c: Bool): U8 ? =>
    if c then return f(c)? else return 1 end

  fun g(c: Bool): U8 ? =>
    if c then g(c)? + 1 else 1 end
```

These compiled before, and now you get "function signature is marked as partial but the function body cannot raise an error". To fix it, remove the `?` from the function and from its calls, and any `try` that then has nothing to catch:

```pony
primitive P
  fun f(c: Bool): U8 =>
    if c then return f(c) else return 1 end

  fun g(c: Bool): U8 =>
    if c then g(c) + 1 else 1 end
```
