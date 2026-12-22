## Fix pony-lsp losing files and errors when it compiles more than once

If you opened a file while pony-lsp was compiling something else, it could be left without any results until you saved it. With files from two packages open when your editor started, that was the case for one of them. If you saved a fix while a compile was failing, the fix wasn't noticed and the old error stayed. pony-lsp now compiles those files after the running compile, in the order you opened or saved them.

If your editor requested the outline of a file before pony-lsp had a result for it, the outline was empty, and stayed that way in editors that only ask once, such as Zed and Visual Studio Code. pony-lsp now waits for the compile and then answers.

Compiling one project also removed the errors of every other project from your editor, even if they were still there. Errors now stay until the project is compiled again, or the package they're in compiles without errors. After you save a file and its package is compiled, programs that failed to compile before are compiled again, because they could be using that package.

If you use the `pony_compiler` library, `SourceFile.len` and `SourceFile.hash()` no longer include a null byte at the end of the file.
