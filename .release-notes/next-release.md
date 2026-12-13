## Fix `return` at the end of a `with` block being rejected when the block isn't at the end of the method

ponyc rejected a `return` that was the last expression of a `with` block, wherever the `with` block was. That is right when the `with` block ends the method, because the `return` then exits nothing early. It was wrong when the `with` block doesn't end the method, for example when the block is inside an `if` or a loop and the method has more code after that. This program didn't compile:

```pony
class Resource
  fun dispose() => None

primitive P
  fun f(cond: Bool): U8 =>
    if cond then
      with r = Resource do
        return 1
      end
    end
    2
```

```
Error:
main.pony:8:9: use return only to exit early from a with block, not at the end
        return 1
        ^
```

ponyc now accepts it. `f(true)` disposes `r` and returns `1`. A `return` at the end of a `with` block that ends the method is still an error.

## Report unreachable code after a `with` block, a `for` loop or a parenthesized sequence that always jumps away

ponyc reports code that follows an expression that always jumps away, such as an `if` whose branches all `return`. It didn't report that code in three cases: after a `with` block, after a `for` loop whose body and `else` clause both jump away, and when the expression was inside parentheses. Each of these methods compiled, and its last line never ran:

```pony
class Resource
  fun dispose() => None

primitive P
  fun f(cond: Bool, out: OutStream) ? =>
    with r = Resource do
      if cond then return else error end
    end
    out.print("never printed")

  fun g(xs: Array[U8] box, out: OutStream) ? =>
    for x in xs.values() do
      return
    else
      error
    end
    out.print("never printed")

  fun h(cond: Bool, out: OutStream) ? =>
    (if cond then return else error end)
    out.print("never printed")
```

One form didn't compile at all. When both branches of the `if` in a `with` block were a `return` and a `let` followed the block, ponyc failed with "Module verification failed: Terminator found in the middle of a basic block" and printed "Please file an issue ticket":

```pony
with r = Resource do
  if cond then return else return end
end
let x = "never assigned"
```

ponyc now rejects all of these with "unreachable code", as it already did for a `while` loop and for an `if` without parentheses. If this breaks your build, delete the code that the error points to. It never ran.

Before:

```pony
with r = Resource do
  if cond then return else error end
end
out.print("never printed")
```

After:

```pony
with r = Resource do
  if cond then return else error end
end
```

