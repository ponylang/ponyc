## Fix match patterns that are sequences of more than one expression

A pattern in a `match` can be a sequence of expressions, such as `(env.out.print("checking"); U32(1))`. Like any sequence, it runs each expression in order, and its value is the value of the last one. The match compares the subject with that last value.

Before this fix, some of these patterns made `ponyc` abort with an assertion failure. In a tuple pattern, an element that was a sequence was compared using its first expression instead of its last, and its other expressions never ran. The compiler counted a tuple element such as `(true; true)` as covering both `true` and `false`, and the program then took that case when the element was `false`. A pattern whose earlier expressions had a type without an `eq` method, such as `(env; U32(1))`, failed to compile.

```pony
match (U32(1), U32(2))
| (U32(1); U32(99), U32(2)) =>
  // Before: compared U32(1) and took this case.
  // Now: compares U32(99) and doesn't take this case.
  None
end
```

A sequence pattern runs at the same point as any other value pattern. When the subject's type can't match the pattern's type, the pattern doesn't run. In a tuple pattern, the elements are checked from left to right, and the check stops at the first element that doesn't match.

A match whose only `Bool` case is a sequence ending in `true` no longer covers `false`. If the match is marked `\exhaustive\`, it now fails with "match marked \exhaustive\ is not exhaustive". Otherwise, the match's type now includes `None`, so code such as `let r: U32 = match ...` fails with "right side must be a subtype of left side". Add a case for `false` or an `else`:

```pony
// Before: compiled, and took the first case when b was false.
let r: U32 = match (b, x)
| (true; true, let y: U32) => y
end

// Now:
let r: U32 = match (b, x)
| (true; true, let y: U32) => y
| (false, let y: U32) => y + 1
end
```

A match with one case that is a sequence ending in `true` and another that is a sequence ending in `false` used to fail with "match contains unreachable cases". It now compiles.
