## Fix a consume on a branch that ends in `error` being missed by the `try`'s `else` clause

When a branch consumed a variable and then raised an `error`, the `try`'s `else` clause didn't see the consume, so it could still use the variable:

```pony
let x: String iso = recover String end
var keep: String val = ""
try
  if env.args.size() < 100 then
    keep = consume x
    error
  end
else
  x.append("-mutated") // changed the string `keep` holds
end
```

This now fails with "can't use a consumed local or field in an expression". The same applies to a `match` case that consumes and raises an `error`.

The code after the `try` also sees the consume now. As a result, reassigning such a variable in the `else` clause is now rejected with "can't reassign to a consumed identifier in a try expression unless it is reassigned in the same expression", as it already was when the consume wasn't on a branch.
