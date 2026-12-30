## Report indeterminate subtype checks when collapsing union and intersection members

`ponyc` no longer silently drops a union or intersection member when a subtype check stops as indeterminate (for example on an expansive recursive interface). Previously, dropping that member could collapse an expected type to a single concrete capability and trigger constructor recovery, or silently collapse an ambiguous joined type. `ponyc` now keeps both members, reports a compile error when constructor recovery depends on that collapse, and rejects ambiguous type joins.
