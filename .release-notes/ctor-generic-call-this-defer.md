## Fix rejection of `this` in generic calls inside a constructor

In a constructor, `ponyc` now accepts more generic calls where an earlier argument sets the last unset field of `this` and takes its type from the parameter. When a later argument is not used for type inference and uses `this` alongside an `and`, `or`, or `match` expression without an `else` clause, `ponyc` now gives `this` its full capability instead of `tag`. This applies unless that expression can jump out or assign a field or variable that affects a later argument checked during type argument inference.

Previously, `ponyc` typed `this` as `tag` in the argument using `this` before finishing type checking of the earlier argument that sets the last field, causing valid calls to fail with capability or argument type errors.
