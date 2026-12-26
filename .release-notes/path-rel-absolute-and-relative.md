## Fix `Path.rel` returning a wrong path for an absolute and a relative path

`Path.rel` returned a path that leads somewhere else if one of its arguments was absolute and the other one relative. For example, `Path.rel("a", "/b")` returned `..//b`, and joining that with `a` gives `b`. There is no right answer without the current directory, so `Path.rel` now raises an error, as it does for other paths without a relative path between them.

This doesn't change `Path.rel` on Windows, where it makes both paths absolute first. If the first argument is `.`, the result is still the second one, cleaned.
