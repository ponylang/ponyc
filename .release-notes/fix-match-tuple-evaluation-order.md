## Evaluate tuple patterns left to right in match expressions

When a `match` expression had a tuple pattern whose later element could not match a concrete type, the compiler previously skipped the entire case and did not evaluate earlier elements. This happened in generic methods and when matching a call whose concrete method returned a narrower type.

Pony now checks whether the matched value is a tuple with the expected number of elements, then evaluates tuple pattern elements from left to right until the first mismatch. Earlier element expressions now run before a later element fails to match, so their side effects occur.
