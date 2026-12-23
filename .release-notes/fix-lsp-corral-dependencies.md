## Fix pony-lsp not finding some dependencies in corral.json

pony-lsp showed `can't load module` for some dependencies in your `corral.json`, even though your program built with corral. It now finds these:

- Local dependencies outside of your project, such as `../lib` or an absolute path.
- Dependencies in a subdirectory of a repository, such as `github.com/x/y.git/sub`.
- All dependencies of a project that lists a package that doesn't exist. pony-lsp now only ignores that package.

A dependency on another computer, such as `\\host\share\lib`, is still ignored, unless your project is there too.
