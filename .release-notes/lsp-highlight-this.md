## Highlight `this` in `pony-lsp`

With the cursor on a `this`, `pony-lsp` highlighted the name of the type wherever the file uses it, but no `this`. It now highlights each `this` that is written in the same method, because these are the same object. The `this` in a method of an object literal is another object, so that one isn't included.
