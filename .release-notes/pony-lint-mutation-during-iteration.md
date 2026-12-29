## Add a pony-lint rule for mutation during iteration and fix duplicate diagnostics

If you remove entries from a map as you iterate over it, the loop can skip entries. The new `safety/mutation-during-iteration` rule reports calls to `fun ref` methods on the `HashMap`, `HashSet` or `Array` that a `for` loop iterates over. For example, it flags `stock.remove(name)?` inside a loop over `stock.pairs()`. You can collect the keys in an array and remove them from the map in a second loop.

The rule is off by default because some changes are intentional. To enable it, add this setting to `.pony-lint.json`.

```json
{
  "rules": {
    "safety/mutation-during-iteration": "on"
  }
}
```

If you already have `"safety": "on"`, the rule is on too. You can turn it off separately with `"safety/mutation-during-iteration": "off"`. With the rule on, `pony-lint` type checks modules that contain `for` or `while` loops. You may see type errors in modules that `pony-lint` previously parsed without type checking. The rule only reports mutations in `for` loops.

`pony-lint` also fixes a duplicate diagnostic from `safety/exhaustive-match`. If a field initializer contains a match that needs an `\exhaustive\` annotation, you now get one diagnostic even when the class has several constructors.
