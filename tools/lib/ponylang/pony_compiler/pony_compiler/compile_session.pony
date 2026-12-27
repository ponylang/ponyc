use "files"

use @typeparam_at[Pointer[_AST]](
  type_ast: Pointer[_AST] box,
  scope: Pointer[_AST] box,
  strtab: Pointer[_StrTable] tag)
use @viewpoint_receiver_cap[TokenId](
  type_ast: Pointer[_AST] box,
  opt: Pointer[_PassOpt] tag)

class CompileSession
  """
  Resumable compilation session.

  Unlike `Compiler.compile()`, which discards the compilation state before it
  returns, `CompileSession` keeps that state, so `continue_to()` can resume
  compilation to a higher pass. This enables workflows like: compile to
  `PassParse` to inspect the AST, then continue to `PassExpr` to get type
  information.

  Ownership: `CompileSession` owns the compilation state. `Program` owns the AST
  (freed in `Program._final()`). The session holds a reference to the
  `Program val` to prevent it from being GC'd while the session exists.

  Call `dispose()` to free the compilation state as soon as the session is no
  longer needed. A session that is never disposed frees its compilation state
  when the session is garbage collected. The compilation state is memory the
  garbage collector doesn't track. Its size doesn't make a collection run
  sooner, so the session can be collected long after its last use. After
  `dispose()`, `errors()` returns a single error that says the session was
  disposed, `continue_to()` returns `false`, `is_sendable()` and `is_subtype()`
  return `false`, and `receiver_cap()` returns `TokenIds.tk_none()`.
  """
  var _pass_opt: Pointer[_PassOpt] tag
  var _program: (Program val | None)
  // Not null exactly when _program is a Program.
  let _raw: Pointer[_AST] val
  var _disposed: Bool

  new create(
    path: FilePath,
    module_search_paths: (String box | ReadSeq[String val] box) = [],
    user_flags: ReadSeq[String val] box = [],
    release: Bool = false,
    limit: PassId = PassAll,
    verbosity: VerbosityLevel = VerbosityQuiet)
  =>
    """
    Compile the source at `path` up to `limit`, keeping the compilation state
    for later resumption. Arguments mirror `Compiler.compile()`.
    """
    _disposed = false
    _pass_opt = @pass_opt_new()
    @pass_opt_set_verbosity(_pass_opt, verbosity())
    @pass_opt_set_limit(_pass_opt, limit())
    @pass_opt_set_release(_pass_opt, release)
    for user_flag in user_flags.values() do
      @define_userflag(@pass_opt_user_flags(_pass_opt), user_flag.cstring())
    end

    @codegen_pass_init(_pass_opt)
    match \exhaustive\ module_search_paths
    | let single: String box =>
      @module_add_paths(single.cstring(), _pass_opt)
    | let multiple: ReadSeq[String val] box =>
      for search_path in multiple.values() do
        @module_add_paths(search_path.cstring(), _pass_opt)
      end
    end

    _raw = @program_load(path.path.cstring(), _pass_opt)
    _program =
      if _raw.is_null() then
        None
      else
        Program.create(AST(_raw, @pass_opt_strtab(_pass_opt)))
      end

  fun program(): (Program val | None) =>
    """
    Returns the compiled program, or `None` if compilation failed.
    """
    _program

  fun ref errors(): Array[Error] val =>
    """
    Returns the compilation errors.

    Useful when `program()` returns `None` or `continue_to()` fails.
    """
    if _disposed then
      return recover val
        [Error.message("CompileSession.errors() was called after dispose().")]
      end
    end
    try
      _Errors.extract(@pass_opt_errors(_pass_opt))?
    else
      recover val
        [ Error.message(
          "Compilation failed but libponyc produced no error messages.")]
      end
    end

  fun ref continue_to(limit: PassId): Bool =>
    """
    Resume compilation from the current pass level to `limit`.

    Returns `true` on success, `false` on failure. On failure, call
    `errors()` to retrieve error details.

    You can't continue a program that has an error. After a pass has failed,
    this returns `false` for that pass and every later one, and `errors()` stays
    the same.
    """
    if _disposed or _raw.is_null() then return false end
    @pass_opt_set_limit(_pass_opt, limit())
    @ast_passes_program(_raw, _pass_opt)

  fun box is_sendable(type_ast: AST box, scope: (AST box | None) = None): Bool
  =>
    """
    True when the given type is sendable (iso, val, or tag).
    Handles nominal, union, intersection, tuple, and arrow types. Returns
    `false` for the type of an expression that has no value, such as
    `let x = y` if nothing uses the result of the assignment.

    If you pass `scope`, each type parameter has the constraint that holds at
    that node. So `A` is sendable in the body of
    `iftype A <: Any val then ... end`. The program must be compiled to at least
    `PassExpr` for that. Without `scope`, a type parameter has the constraint
    that it has in `type_ast`. For the type of a definition, that's the declared
    one. For the type of an expression in an `iftype`, it's the one from the
    `iftype`.
    """
    if _disposed then return false end
    match \exhaustive\ scope
    | let node: AST box =>
      let type_raw =
        @typeparam_at(type_ast.raw, node.raw, @pass_opt_strtab(_pass_opt))
      let sendable = @sendable(type_raw, _pass_opt)
      @ast_free_unattached(type_raw)
      sendable
    | None => @sendable(type_ast.raw, _pass_opt)
    end

  fun box receiver_cap(type_ast: AST box): TokenId =>
    """
    The capability that a value of the given type has when you call a method on
    it. For a viewpoint, that is the capability that you get through it: `box`
    for `this->Foo ref`, or for `A->Foo ref` with `A: String #read`.

    The result is for the type as you give it. For `Foo iso!`, it's `tag`. For
    `Foo iso`, it's `iso`, although a method call on a variable with that type
    uses an alias of the value. The result doesn't tell you if the type has a
    `^`.

    A type parameter can have a set of capabilities, such as
    `TokenIds.tk_cap_read()` for `A: Any #read`.

    `type_ast` must be a type, such as the result of `AST.ast_type()`, in a
    program that is compiled to at least `PassExpr`. Returns
    `TokenIds.tk_none()` for a viewpoint that you can't read through, because
    the left side can be a `tag`. You can only call behaviors on such a value.
    Also returns it for a type without a capability of its own, such as a union,
    an intersection or a tuple. For a union, ask for each member.
    """
    if _disposed then return TokenIds.tk_none() end
    @viewpoint_receiver_cap(type_ast.raw, _pass_opt)

  fun box is_subtype(
    sub_def: AST box,
    sub_cap: TokenId,
    super_def: AST box,
    super_cap: TokenId)
    : Bool
  =>
    """
    True when a nominal type built from `sub_def` at `sub_cap` is a
    subtype of a nominal type built from `super_def` at `super_cap`.
    Both definitions must be entity AST nodes (TK_CLASS, TK_ACTOR,
    TK_PRIMITIVE, TK_TRAIT, TK_INTERFACE, TK_STRUCT).
    """
    if _disposed then return false end
    @is_subtype_for_defs(
      sub_def.raw, sub_cap, super_def.raw, super_cap, _pass_opt)

  fun ref dispose() =>
    """
    Free the session's compilation state now. Safe to call multiple times.
    """
    if not _disposed then
      _disposed = true
      _CompilationState.free(_pass_opt, not _raw.is_null())
      _pass_opt = Pointer[_PassOpt]
    end

  fun _final() =>
    if not _disposed then
      _CompilationState.free(_pass_opt, not _raw.is_null())
    end

primitive _CompilationState
  fun free(pass_opt: Pointer[_PassOpt] tag, has_program: Bool) =>
    """
    Free the compilation state that `pass_opt` points to. When `has_program`
    is true, a `Program` owns the string table, and `free` leaves the table for
    that `Program` to free. Otherwise `free` frees the table too.
    """
    @module_done(pass_opt)
    @codegen_pass_cleanup(pass_opt)
    // Take the table here, not when the session is created:
    // CompileSession.continue_to still uses it.
    if has_program then
      @pass_opt_take_strtab(pass_opt)
    end
    @pass_opt_free(pass_opt)
