## Remove unchecked pointer offsets

Without using FFI, Pony code could build a pointer at any offset from an `Array` or `String`, including past the end of its memory. `Pointer.offset` accepted any offset, and so did the offset parameter of `cpointer`. A pointer past the end of an allocation can point into memory that another actor owns. When that pointer was sent in a message, the garbage collector read the other actor's memory from the wrong actor, which is a data race.

`Pointer.offset` is now private to the `builtin` package. `Array.cpointer` and `String.cpointer` no longer take an offset; `cpointer()` returns a pointer to the start of the value's memory. To get a pointer at an offset, use the new partial `cpointer_at(offset)?`. The offset counts elements for an `Array` and bytes for a `String`. `cpointer_at` raises an error when the offset isn't 0 and is `space()` or greater. A null-terminated `String` also allows offset `space()`, which is the extra byte it keeps for its terminator.

`cpointer_at` checks only the pointer. If C reads or writes the data, keep the length within `size() - offset`:

Before:

```pony
@write(fd, data.cpointer(sent), data.size() - sent)
```

After:

```pony
if sent < data.size() then
  try @write(fd, data.cpointer_at(sent)?, data.size() - sent) end
end
```

`cpointer_at(size())?` can raise, depending on the value's spare space. Code that passed C a pointer at `size()` with a length of 0 must pass `cpointer()` instead:

Before:

```pony
@f(buffer.cpointer(buffer.size()), 0)
```

After:

```pony
@f(buffer.cpointer(), 0)
```

Code that called `.offset(n)` on a pointer it got from `cpointer()` should call `cpointer_at(n)?` on the `Array` or `String` instead. Code that offset a pointer it got from C has no `Array` or `String` to call `cpointer_at` on. Convert the pointer to an address with `usize()`, add the offset in bytes, and pass the address to a C function declared to take a `USize`:

Before:

```pony
use @memcpy[Pointer[U8]](dst: Pointer[U8] tag, src: Pointer[U8] tag, n: USize)

@memcpy(out.cpointer(), from_c.offset(n), len)
```

After:

```pony
use @memcpy[Pointer[U8]](dst: Pointer[U8] tag, src: USize, n: USize)

@memcpy(out.cpointer(), from_c.usize() + n, len)
```

`RuntimeBackend.sendv` now raises an error when `first_buffer_byte_offset` is greater than the size of the first buffer. Before, the length of the first buffer wrapped around. On Windows, the operating system got a length far past the end of the buffer. On other platforms, the send failed with an error.
