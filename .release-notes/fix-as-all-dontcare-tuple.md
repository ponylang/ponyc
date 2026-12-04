## Fix compiler crash on `as` with a tuple of only `_`

Casting a value with `as` to a tuple whose elements are all `_`, such as `a as (_, _)`, crashed the compiler with a segmentation fault when the value's type wasn't already a subtype of that tuple type. The compiler now reports `Cannot treat value as "don't care"`.
