## Fix valid `match` expressions rejected for a type parameter with large unions

When the constraint of a type parameter combined two unions with many members, `ponyc` could treat a `match` that covers every value as not exhaustive. An `iftype` condition also combines two unions like this:

```pony
primitive P
  fun f[A: (Number | String)](x: A, y: Bool): U8 =>
    iftype A <: (Number | String) then
      match (x, y)
      | (let n: Number, _) => 1
      | (let s: String, true) => 2
      | (let s: String, false) => 3
      end
    else
      0
    end
```

The error was "function body isn't the result type". The method compiles now.

If you added an `else` to such a `match`, you now get the error "match is exhaustive, the else clause is unreachable":

```pony
      match (x, y)
      | (let n: Number, _) => 1
      | (let s: String, true) => 2
      | (let s: String, false) => 3
      else
        4
      end
```

Remove the `else` to compile it.
