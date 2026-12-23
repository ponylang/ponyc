## Fix pony-lsp ranges of methods that end with a lambda or an object literal

If a method ended with a lambda or an object literal, its range in pony-lsp ended where the literal started. If your cursor was in the literal, the outline of your editor didn't show the method, and if you folded the method, most of the literal stayed. Now the range of the method includes the literal.

If you expanded the selection in a lambda, a lambda type or an object literal, the next step after it was the whole file. Now it's the code around it, then the method and then the type.

An `if`, a `match` or another block in a lambda now has a fold, and so does a constructor of an object literal.
