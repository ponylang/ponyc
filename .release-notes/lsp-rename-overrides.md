## Rename overriding methods in pony-lsp

If you renamed a method of a trait, the methods that override it kept the old name:

```pony
trait Named
  fun name(): String => "?"

class Dog is Named
  fun name(): String => "dog"
```

If you renamed `name` in `Named` to `title`, `Dog.name` didn't override it anymore. A call of `title` on a `Dog` then returned `?`. If the method in the trait had no body, the program didn't compile. It was the same if you started from `Dog.name`.

Rename now changes the method, the ones that override it, and the ones that it overrides. If a class gets a method from two traits, the methods of both are renamed.

If one of them is outside of your workspace, you get an error, and nothing is renamed. So you can't rename a `string` that overrides the one of `Stringable` anymore. It's the same if the compiler added one of the methods, such as a `create`.

A class that fits an interface doesn't have to name it in an `is`. Rename doesn't look for these classes. It also still leaves out some calls, such as `t.name()` if the type of `t` is a type parameter. The compiler reports them after the rename.
