## Require a method of your own if you inherit it both with and without a body

A type can get the same method from two traits or interfaces, with a body from one and without a body from the other. The type used that body, and nothing told you about it. That's wrong if a trait leaves out the body on purpose:

```pony
trait Named
  fun name(): String => "unknown"

trait MustHaveName is Named
  fun name(): String

trait Tagged is Named

class Dog is (MustHaveName & Tagged)
```

`MustHaveName` requires each class to have its own `name()`. But `Dog` got the one from `Named` through `Tagged`, and no error said that `Dog` has no name of its own. If you only used `MustHaveName`, there was an error.

Now a class, actor, primitive or struct that gets both has to write the method itself, also if the two traits have nothing to do with each other. If it doesn't, the error is `method 'name' is provided both with and without a body, local disambiguation required`.

The same goes for a method with `iftype` specializations in one trait, if another trait declares the method without them. That error says that the `provided types have different iftype specializations of method`, and a trait or an interface that gets both has it too.

To fix the error, write the method in the type. If you don't need one of the two traits, you can also remove it from the list. In this program, `HasGreeting` is an interface, so `Host` still is one without listing it:

Before:

```pony
trait Greeter
  fun greeting(): String => "Hello"

interface HasGreeting
  fun greeting(): String

class Host is (Greeter & HasGreeting)
```

After:

```pony
trait Greeter
  fun greeting(): String => "Hello"

interface HasGreeting
  fun greeting(): String

class Host is Greeter
```

With a trait in place of the interface, `Host` needs both in its list and its own `greeting()`:

```pony
class Host is (Greeter & MustGreet)
  fun greeting(): String => "Hi"
```

A type can still get a method in more than one way if it's written in one place only. It can also still get it from several traits if none of them has a body for it.
