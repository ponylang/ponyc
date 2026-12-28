## Fix type names for lambda types that use `this->`

An error message about a lambda type that uses `this->` showed a type parameter and a type argument that aren't in the program:

```pony
class S

class C
  fun box f(x: {(this->S ref)}) => None
  fun box g() => f("no")
```

```
parameter type requires {($This->S ref)}[this->String ref] ref^
```

Now the message has the type that you wrote:

```
parameter type requires {(this->S ref)} ref^
```

Where the receiver of the method is known, the message has its capability instead of `this`. If you call `f` on a `C val`, the message says `{(val->S ref)}`.

Messages about some object literals and lambdas also had an extra type argument, `this->String ref`. They don't anymore. The same extra parts are gone from the documentation that `pony-doc` generates and from the inlay hints of `pony-lsp`.
