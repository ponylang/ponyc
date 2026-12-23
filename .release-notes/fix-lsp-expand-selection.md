## Fix pony-lsp ranges that end in the wrong place

If you expanded the selection from `yy` in `k(1, yy)`, the next steps were `1` and then `k(1, yy` without the `)`. Now they're `1, yy` and `k(1, yy)`.

A method or a type that ended with a closing bracket or an `end` often didn't have it in its range, in the outline, go to definition, the call hierarchy and the type hierarchy. Other ranges had some of the text after them, such as `Array[U8] =` for the type of a field. Now a range ends where the code does.
