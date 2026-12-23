## Fix wrong matches and crashes when a method's types differ from its trait's

A type can implement two traits that declare different types for one method, if its own method accepts both. When both traits' methods took a tuple, a call through one trait could give the method a tuple with the element types of the other. Here, both calls returned `"foo"`:

```pony
class val Foo

trait val T1
  fun f(p: (String, U8)): String

trait val T2
  fun f(p: (Foo, U8)): String

class val C is (T1 & T2)
  fun f(p: Any val): String =>
    match p
    | (let s: String, _) => s
    | (let x: Foo, _) => "foo"
    else
      ""
    end

actor Main
  new create(env: Env) =>
    let t1: T1 = C
    let t2: T2 = C
    env.out.print(t1.f(("a", 1)))
    env.out.print(t2.f((Foo, 2)))
```

The first call returns `"a"` now. A call like this could also crash the program. So could a call if the traits' methods took different unions with a number in them, or returned different tuples. Behaviors had the same problems. So did a lambda used as two function types, and a type that implements one generic trait with two different tuple types as its type argument.

When a method raised an error in a call through a trait, the program could also crash, or continue as if there were no error. This happened if the trait's method returned a tuple or a number and the type's own method returned a union, such as a union of tuples. It also happened if only an element of a returned tuple differed in this way. For example:

```pony
trait val T
  fun f(): (Any val, U8) ?

class val C is T
  fun f(): ((Foo, U8) | (String, U8)) ? => error
```

The caller gets the error now.

A call through a trait or a union could also crash, or run a method of the wrong class, if a program used one generic class or trait with both an `iso` and an `iso^` type argument, even without a tuple. Here, naming `Page[String iso^]` was enough to break the call through `Text[String iso]`:

```pony
trait Text[A]
  fun text(): String

class Page[A] is Text[A]
  fun text(): String => "text"

actor Main
  let _page: (Page[String iso^] | None) = None

  new create(env: Env) =>
    let t: Text[String iso] = Page[String iso]
    env.out.print(t.text())
```

The program prints `text` now. A tuple with such a class in it could cause the same crash when it was converted from a union.
