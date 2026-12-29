## Fix `--thin-lto` rejecting valid `\noalloc\` calls across packages

We fixed `ponyc --thin-lto` rejecting valid `\noalloc\` methods that pass a locally allocated object to a cross-package virtual call or `\noinline\` callee, even though `ponyc` accepts the same program with full LTO.

Previously, `ponyc --thin-lto` reported heap allocation errors in four cross-package patterns: virtual calls to `\noalloc\` trait methods, virtual calls to bare methods, virtual calls to targets that transitively call a `\noalloc\` method with a virtual call, and calls passing a locally allocated object (directly or inside a tuple) to a `\noalloc, noinline\` method. With `--thin-lto`, `ponyc` now promotes those locally allocated objects to the stack and links these programs without a heap allocation error, matching full LTO.
