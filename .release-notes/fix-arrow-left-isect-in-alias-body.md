## Fix invalid intersections on arrow left sides hidden in type alias bodies

`ponyc` could accept an invalid intersection type on the left side of a viewpoint arrow (`->`) inside a type alias body when a modifier such as `^` or `!` simplified the arrow.

`ponyc` now checks the left side of the arrow when the alias is used and reports the invalid intersection as a compile error.
