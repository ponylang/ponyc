## Fix `Iter` returning elements that don't exist if their type is `Any`

If the type of the elements of an `Iter` was `Any val`, `Any tag` or an interface without methods, `next` could return an internal object of the `itertools` package instead of the next element. It also never raised an error at the end, so a loop that called `next` until it got an error didn't end. This happened after `filter`, `filter_map`, `filter_stateful`, `filter_map_stateful`, `dedup`, `maybe`, `skip_while`, `step_by`, `take_while` and `unique`.

A `for` loop calls `has_next` first, which avoided the problem in most cases. But a `flat_map` after one of these methods started with the internal object, and `dedup` could lose the first element.

`next` now returns the next element, or raises an error if there is none.
