## Fix wrong results when copying a `String` or an `Array` into itself

`String.insert_in_place`, `Array.copy_to` and `Array.copy_from` could give wrong results if you used one object as the source and the target, and the two parts of it overlapped. It depended on the C library. We saw it with musl, which Alpine Linux uses. On OpenBSD, the program could stop. We didn't see a problem on Linux with glibc on x86-64.
