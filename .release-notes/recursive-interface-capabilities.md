## Fix a recursive interface accepting a class whose method returns the wrong capability

When an interface's method returns the interface itself, the check of whether a class is a subtype of the interface ignored the capability of that method's result. So this compiled, though `C.f` returns a `ref` where `I.f` requires an `iso^`:

```pony
interface I
  fun ref f(): I iso^

class C
  fun ref f(): C ref => this

actor Main
  new create(env: Env) =>
    let i: I = C
```

A program could use that to get an `iso` reference to an object it still held another reference to, and send it to another actor, or to write through a `box` reference returned where the interface promised a `ref`. The same was true when the capabilities differed only in a type argument, such as a method returning `I[String iso]` where the interface was checked as `I[String ref]`, and in a type parameter's constraint check. These programs are now rejected: the class isn't a subtype of the interface, or the type argument is outside its constraint.

A recursive interface whose method rotates the interface's type arguments, such as `fun rot(): I[B, C, D, A]` in `interface I[A, B, C, D]`, was rejected with "recursion through generic typeargs that grow at each level" when the rotation took four steps to repeat. It's now accepted.
