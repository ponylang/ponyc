## Fix union folding hiding invalid intersections in type aliases and viewpoints

`ponyc` could accept an invalid intersection type (such as intersecting two classes) when it appeared inside a union in a type alias body, a type alias default type argument, a lambda type inside a type alias, a type argument to a type alias, or a viewpoint-adapted type. Simplifying the union could drop that union member before `ponyc` checked the intersection.

`ponyc` now checks those intersections even when the enclosing union simplifies, and reports invalid intersections as compile errors.
