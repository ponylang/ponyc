## Accept a type that combines traits with different default arguments

A trait or an interface couldn't combine two others that have the same method with different default arguments. The error was "clashing definitions for method 'greet' provided". That was also the case if only the text differed, as with `1` and `U8(1)`:

```pony
trait Polite
  fun greet(name: String = "sir"): String

trait Casual
  fun greet(name: String = "mate"): String

trait Greeter is (Polite & Casual)

class Robot is Greeter
  fun greet(name: String = "human"): String => "Hello, " + name
```

This compiles now. A call that leaves out an argument runs the default argument of the method that runs, so `greet()` on a `Robot` gives `Hello, human`, whether the call goes through `Greeter`, `Polite` or `Casual`.

Both methods must still have a default argument for the same parameters, and a `= __loc` only goes with another `= __loc`.
