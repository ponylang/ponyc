## Fix compiler crash when a variable without a type gets no value

`ponyc` crashed if the right side of an assignment always jumps away, and the variable on the left has no type:

```pony
primitive P
  fun f() =>
    let x = (return)
```

It's an error now: "the right side of an assignment can't be an expression that jumps away with no value". The same crash happened for an iterator of a `for` loop and for the initialiser of a `with` block. Their errors start with "an iterator of a for loop" and "the initialiser of a with block".

A variable with a type already got an error, "right side must be something that can be assigned". It gets the new message now.

If the program had a type error before the assignment, `ponyc` didn't crash, but it left out the error for the assignment. Now it reports both.
