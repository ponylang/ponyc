## Rename the completeness pass to flow

The `completeness` pass is now called `flow`. The pass checks that variables and fields have a value where they're used, that nothing uses a variable after a `consume`, that a `let` or `embed` field is assigned only once, and that a constructor gives every field a value. The old name only described the last of those.

There's no alias for the old name. If you stop the compiler at that pass, change the name you give to `--pass`:

```bash
# Before
ponyc --pass=completeness

# After
ponyc --pass=flow
```

The output of `--pass-timings` and `--pass-timings-json` uses the new name too.

If you use the `pony_compiler` library, change `PassCompleteness` to `PassFlow`. Its number is still 11.

```pony
// Before
CompileSession(path, package_paths where limit = PassCompleteness)

// After
CompileSession(path, package_paths where limit = PassFlow)
```
