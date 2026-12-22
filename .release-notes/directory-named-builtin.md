## Fix compile errors when a directory is named `builtin`

If the directory of a package had a directory named `builtin` in it, ponyc used that directory in place of the `builtin` package of the standard library. The program failed to compile with errors such as `can't find definition of 'None'`. The same thing happened when you ran ponyc in a directory that had a `builtin` directory in it, or when `pony_modules` had a package named `builtin`, even if the program didn't use that package.

`use "builtin"`, and the types that every Pony file has without a `use`, no longer come from a `builtin` directory in your package, in the current directory, or in `pony_modules`. They come from the standard library. To use your own package in a directory named `builtin`, give a relative path:

```pony
use b = "./builtin"

actor Main
  new create(env: Env) =>
    env.out.print(b.Helper())
```

If your package has a directory named `builtin`, and you write `use b = "builtin"` and then use a name that only that directory has, the error says to use `"./builtin"`.
