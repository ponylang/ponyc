primitive _InvariantViolation
  """
  Panic for a branch that runs only if this package's own offset or size
  bookkeeping is wrong, such as a computed offset outside its buffer.

  Prints the location to stderr, then exits. Use `_Unreachable` for any
  other branch the compiler can't prove impossible.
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
