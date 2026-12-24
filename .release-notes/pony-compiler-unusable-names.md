## Remove `AST.source`, `AST.module_data`, `SymStatus` and `SymStati` from `pony_compiler`

We removed four names from the `pony_compiler` library that gave you nothing that you could read:

- `AST.source` and `AST.module_data` returned handles to data that's private to the library. Use `AST.source_file` and `AST.source_contents` for the source of a node, and `Module` for the data of a module.
- `SymStatus` and `SymStati` were for the status of a symbol, and no public method returned one.

If you used `AST.source` to find out if a node has a source, use `AST.source_contents`.

Before:

```pony
if ast.source().is_none() then
```

After:

```pony
if ast.source_contents() is None then
```
