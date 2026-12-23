## Fix `pony-lint` skipping most rules in subdirectories

When you gave `pony-lint` a directory, it skipped most rules for each package that was in a subdirectory of another package. It only ran the few rules that check plain text, such as `style/trailing-whitespace`. For example, with the same long line in `a/a.pony` and `a/b/b.pony`, it reported only the first one:

```
$ pony-lint a
a/a.pony:9:81: error[style/line-length]: line exceeds 80 columns (99)
```

`pony-lint` now runs every rule on every package that it finds. If you lint a project that has packages in subdirectories, you can get reports for code that you haven't changed. To lint a subdirectory in a different way, put a `.pony-lint.json` in it.

## Fix wrong `style/control-structure-alignment` reports after a match guard

`pony-lint` took the `if` of a match guard for the start of an `if` block. In code such as this, it took a later `end` for the one that closes the `while`. It could then report that `end` as misaligned, or miss a `while` whose own `end` was in the wrong column:

```pony
while true do
  match x
  | let n: U8 if n > 1 => foo()
  end
end
```

A character literal with a double quote in it, `'"'`, could cause the same kind of report. Both are fixed.
