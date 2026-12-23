## Fix missing inlay hints in pony-lsp

`pony-lsp` left out most inlay hints for code in an object literal or a lambda:

```pony
let outer = U32(1)
object is Runner
  fun run(x: U32): U32 =>
    let inner = x + outer
    inner
end
```

`outer` had the hint `: U32 val`, and `inner` had none. Now the variables, fields and methods in a literal have their hints, and so does a variable in the capture list of a lambda. The parameters and the return type of a lambda still have none.

Hints were also missing for some specialized methods, and for methods that are written between two versions of a specialized method. They have their hints now.

The variable in a `with` could have the same hint twice, and there could be a hint where an object literal or a lambda uses a variable from outside of it. Neither happens anymore.
