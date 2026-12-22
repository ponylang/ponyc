## Fix pony-lsp finding nothing in projects opened through a symlink

When you opened a project through a path with a symlink in it, hover, go to definition, find references, document symbols and the rest of pony-lsp's features found nothing. Errors were reported for the file's real path, so your editor didn't show them in the file you had open. One symlink anywhere in the path was enough. On macOS, `/tmp` is a symlink.

These features now work in such a project, and results and errors use the path you opened. If you have the same file open through both paths, errors show up in both.

In any project, if you closed a file that had errors and then fixed them, your editor could keep showing them. They now go away the next time that package is compiled by itself, or when a program that uses it compiles without errors.
