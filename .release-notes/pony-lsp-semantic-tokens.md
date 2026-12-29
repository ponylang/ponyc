## Add semantic highlighting and fix references and stale symbols in pony-lsp

If your editor supports full semantic tokens, it can now highlight Pony capabilities and distinguish a field from a local variable. For example, in `let name: String val = user.name`, the first `name` is a local variable, the second is a field, and `val` is a capability. Your theme determines how they look.

`pony-lsp` uses the compiled file. Save your changes to update the highlighting.

Find References now includes types you write in array literals. For example, a search for `Point` includes the type in `[as Point: p]`. It skips the inferred type in `[p]`. You can also expand the selection to the written type.

If you delete a file while it is open in your editor, the server used to show its old symbols even after it compiled the package again. The server now clears those symbols when a successful compilation leaves out the file.
