## Fix pony-lsp leaving guards and default values out of signatures

Hover and signature help in pony-lsp didn't show the default values of parameters and type parameters, so you couldn't see which arguments you can leave out. They now show each default value as you wrote it, or `...` if it has more than one line.

Hover on the declaration of a method didn't show its guard. Now it does, for example `iftype A <: U8 val`.

If you called a method that has specialized versions, such as `Array.clone`, there was no hover and no signature help. You now get those of the version without a guard.
