## Fix local variables overwriting each other

A local variable could get the value of another local variable. This could happen when a method assigned a local on more than one path, such as in two branches of an `if`, a `match` or a `try`, or in a loop and its `else`, and one of those paths had another local:

```pony
actor Main
  new create(env: Env) =>
    env.out.print(size(false).string())

  fun size(b: Bool): USize =>
    var x: String
    if b then
      x = "one"
    else
      x = "two"
      var y: Array[U64] = [1; 2; 3; 4; 5; 6; 7]
      if y.size() == 0 then return 0 end
    end
    x.size()
```

Compiled with `--debug`, this program printed `7` instead of `3`, because `x` held the array. Without `--debug`, a local could get the value of another one if the program passed its address to C with `addressof`.

In an assignment such as `let old = (x = 99)`, `old` gets the value that `x` had before. It could get a wrong value instead. This could happen without `--debug`, if the program had passed the address of `x` to C and another path through the method consumed `x`.

Now each local keeps its own value. Some methods use more stack space than before, mostly in programs compiled with `--debug`.
