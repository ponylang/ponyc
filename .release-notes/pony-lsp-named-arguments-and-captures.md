## Fix pony-lsp rename for named arguments and lambda captures

If you renamed the parameter `by` in `fun scale(by: U32)`, pony-lsp left `scale(where by = 2)` unchanged. The call no longer compiled. Renaming `x` in a field declaration could also leave the last `x` in `{()(x) => x}` unchanged.

Rename now changes the name at the call and the uses in the lambda body. Find References and document highlights include those uses too.

If the workspace uses `a(i) = x`, pony-lsp refuses to rename the `value` parameter of the corresponding `update` method. Pony requires that name for the assignment to compile.
