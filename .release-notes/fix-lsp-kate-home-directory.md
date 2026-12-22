## Fix pony-lsp scanning your home directory when Kate starts it

With Kate's default settings, pony-lsp scanned your whole home directory for Pony packages before it answered anything. If your project was outside of your home directory, pony-lsp didn't read its `corral.json`, so you could get errors that a package can't be loaded. pony-lsp now only scans the folders that Kate says are open.

It also follows changes now. If you add or remove a folder while your editor is running, pony-lsp scans the new one and compiles your open files again if their dependencies changed. When you remove a folder, the errors of its projects go away once you've closed their files.

If your editor doesn't send any folder, you can't rename until it does. Kate and Helix do that if you open a file that isn't in a project.
