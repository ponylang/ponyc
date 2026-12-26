## Fix garbage collection of objects beside a bare lambda in a union of tuples

In a union of tuples, two tuples can hold the same class with different capabilities, where one tuple also has a bare lambda and the other has another bare lambda or a `Pointer[None]`. For such a union, the garbage collector could treat an object as having the wrong capability.

In `((@{(): None}, C tag) | (Pointer[None] tag, C ref))`, it could follow the fields of a `C tag`. If the object belonged to another actor that was changing it, the program could crash.

In `((@{(): None}, C ref) | (@{(U8): None}, C tag))`, it treated every `C` as a `C tag`. It freed the objects in the fields of a `C ref` while the program still held the `C`, so their `_final` ran too early.

Both are fixed. A bare lambda can be held as a `Pointer[None]`, so in the first union the garbage collector can't tell a tuple with a real `Pointer[None]` from one with a bare lambda. It now treats the `C` in both as a `C tag`. So `_final` of an object in a field of a `C ref` in that union can now run while the program still holds the `C`. Before, it ran later. The program can't read that object, because a `match` can't take a `C ref` out of such a union.
