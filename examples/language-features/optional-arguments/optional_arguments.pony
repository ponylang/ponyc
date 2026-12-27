"""
A method with optional arguments can stand in for a shorter one.

`_Greeter` needs a method `greet` with one parameter. `_Formal` has exactly
that. The `greet` of `_Friendly` has a second parameter, which has a default
argument, so a `_Friendly` is a `_Greeter` too. A call through `_Greeter` can't
pass the second argument, and `_Friendly` uses its own default for it.
"""
