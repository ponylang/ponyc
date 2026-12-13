use @pony_os_stderr[Pointer[U8]]()
use @fprintf[I32](stream: Pointer[U8] tag, fmt: Pointer[U8] tag, ...)
use @exit[None](status: I32)

primitive _InvariantViolation
  """
  Panic for a branch that runs only if this package's own offset or size
  bookkeeping is wrong, such as a computed offset outside its buffer.

  Prints the location to stderr, then exits.
  """

  fun apply(loc: SourceLoc = __loc) =>
    @fprintf(
      @pony_os_stderr(),
      ("Internal invariant violated at %s:%lu in %s.%s\n" +
        "Please file an issue at " +
        "https://github.com/ponylang/ponyc/issues\n").cstring(),
      loc.file().cstring(),
      loc.line(),
      loc.type_name().cstring(),
      loc.method_name().cstring())
    @exit(1)
