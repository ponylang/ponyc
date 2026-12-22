## Fix segfaults and wrong values when two traits declare different parameters for one method

A type can implement two traits that declare different parameter types for the same method, if its own method accepts both. Calls through the traits could go wrong.

If the type was an actor, sending a message through a trait could segfault the program:

```pony
trait tag T1
  be f(a: Foo iso)

trait tag T2
  be f(a: Bar iso)

actor A is (T1 & T2)
  be f(a: (Foo iso | Bar iso)) => None
```

If the parameters were tuples, the method could get a tuple with the wrong element types. Here, a `String` passed through `T1` could match as a `Foo`, or the other way around:

```pony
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
```

An actor could also segfault with only one trait, if the trait declared a behavior's parameter as a union of tuples and the actor's behavior took a tuple.
