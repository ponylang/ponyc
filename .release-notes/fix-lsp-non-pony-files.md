## Fix pony-lsp compiling the directory of files that aren't Pony source

pony-lsp treated every file you opened or saved as Pony source and compiled the directory it's in. If you opened `corral.json` or `README.md` in a directory without Pony files, you got the error message "no Pony source files in module" each time. For documents that aren't files on your machine, such as a new document you haven't saved yet or the old side of a diff, it reported errors for paths that don't exist.

It now ignores everything except local files with a name that ends in `.pony` and doesn't start with a dot.

pony-lsp also failed to start if your editor sent the project's location as `file:/path` or `file://localhost/path`, or if a workspace folder was a remote one, such as `vscode-vfs://github/owner/repo`. The first two now work, and remote folders are left out.
