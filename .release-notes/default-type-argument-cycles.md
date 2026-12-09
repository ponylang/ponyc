## Fix crashes on a type parameter default that names its own type

A type alias whose type parameter default names the alias itself crashed the compiler, even when the default is valid. For example, this alias, where `G` stands for `G[G[U8]]`, which is `U8`, now compiles:

```pony
type G[X = G[U8]] is X
```

A default that can only be resolved by using itself, directly or through another type's default, now gets the error "default type argument for 'X' depends on itself" at the definition, whether or not anything uses the type. Before, such a definition crashed the compiler (`type G[X = G] is X`), reported a confusing "type argument is outside its constraint" error where it was used (`class C[X = C]`), or was accepted when nothing used it.
