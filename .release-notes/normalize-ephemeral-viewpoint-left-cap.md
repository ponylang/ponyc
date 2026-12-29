## Fix ephemeral iso^ and trn^ viewpoint origins keeping named receiver types

When a field read or method call adapted a type parameter through a consumed `iso` or `trn` receiver (`Cell[T, U] iso^` or `Cell[T, U] trn^`), `ponyc` kept the named receiver type on the left side of the arrow (`Cell[T, U] iso^->U`) instead of reducing it to its ephemeral capability (`iso^->U` or `trn^->U`). Passing the adapted value to a generic constructor inside an `iftype` branch that narrows `T` caused `ponyc` to infer a type argument containing `Cell[T, U]`, which then failed when captured in a lambda or returned from the branch.

`ponyc` now reduces ephemeral `iso^` and `trn^` named receiver types to bare `iso^` and `trn^` on the left side of viewpoint arrows (`iso^->U` and `trn^->U`), prints the shorter capability form in error messages, and displays it in `pony-lsp` and `pony-doc`.
