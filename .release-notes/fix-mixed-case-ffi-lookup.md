## Fix mixed-case FFI calls breaking later case-differing FFI calls

Calling an FFI function whose name contains uppercase letters no longer causes a later call to a lowercase FFI function with the same letters (such as `@Foo()` followed by `@foo()`) to fail with `An FFI call needs a declaration`.

FFI names now resolve by exact case in any call order: calling an undeclared or ambiguous FFI function no longer breaks calls to another FFI function whose name differs only by case, and calling a declared lowercase FFI function first no longer causes repeated errors on later calls to an ambiguous spelling.
