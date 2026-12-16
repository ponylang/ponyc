## Check tuple assignment targets left to right

At runtime, a tuple assignment such as `(y, steal(consume y).f) = (new_y, 1)` evaluates and assigns targets left to right: `y` receives `new_y`, and `steal(consume y)` then consumes `y`. Previously, the compiler checked all left-hand targets before recording any of their assignments, and counted a target anywhere in the tuple as reassigning a `consume` in any other target. As a result, `y` remained usable after the tuple assignment even though `steal(consume y)` had already consumed it, allowing two `iso` references to the same object.

The compiler now checks tuple assignment targets from left to right, matching runtime evaluation order. A local variable consumed inside a left-hand target is usable after the tuple assignment only when a later target in the tuple reassigns it; consuming a field on the left-hand side remains a compile error. When an earlier target in a tuple assignment defines an explicitly typed or previously declared local variable, reassigns a consumed variable, or initializes a field in a constructor, a later target in the same tuple assignment can read it.

Code that assigned a variable in an earlier tuple target, consumed it in a later target, and then read it afterwards previously compiled and now fails to compile:

```pony
// Previously compiled unsafely, now fails to compile:
(y, steal(consume y).f) = (recover String end, 1)
let s: String tag = y

// Reorder the targets to consume y before reassigning it:
(steal(consume y).f, y) = (1, recover String end)
let s: String tag = y
```
