use "files"

primitive Compiler
  """
  Main entry point for obtaining a `Program` that wraps
  up the Pony `AST` produced by the underlying libponyc.

  This "Compiler" here is calling the libponyc function
  `program_load` and configures it to compile up to the
  `finaliser` pass with `quiet` verbosity. So this is not
  producing any Pony binary, ASM or LLVM IR, but it is
  giving you some convenient wrapper around the libponyc
  `ast_t` that represents the Pony program.
  """
  fun compile(
    path: FilePath,
    module_search_paths:
      (String box | ReadSeq[String val] box) = [],
    user_flags: ReadSeq[String val] box = [],
    release: Bool = false,
    limit: PassId = PassAll,
    verbosity: VerbosityLevel = VerbosityQuiet)
    : (Program val^ | Array[Error] val^)
  =>
    """
    Compile the pony source code at the given `path` with
    the paths in `module_search_paths` to look for "used"
    modules. Those can be colon-separated lists of paths.

    It is commonly used with PonyPath, extracting the
    PONYPATH environment variable.
    """
    let pass_opt = @pass_opt_new()
    @pass_opt_set_verbosity(pass_opt, verbosity())
    @pass_opt_set_limit(pass_opt, limit())
    @pass_opt_set_release(pass_opt, release)
    for user_flag in user_flags.values() do
      @define_userflag(@pass_opt_user_flags(pass_opt), user_flag.cstring())
    end

    @codegen_pass_init(pass_opt)
    // avoid calling module_init
    // get the search paths from the arguments
    match \exhaustive\ module_search_paths
    | let single: String box =>
      @module_add_paths(single.cstring(), pass_opt)
    | let multiple: ReadSeq[String val] box =>
      for search_path in multiple.values() do
        @module_add_paths(
          search_path.cstring(), pass_opt)
      end
    end

    // TODO: parse builtin before and keep it around,
    // so we don't need to process it over and over
    let program_ast =
      @program_load(path.path.cstring(), pass_opt)
    let res =
        if program_ast.is_null() then
          try
            _Errors.extract(@pass_opt_errors(pass_opt))?
          else
            recover val
              [ Error.message(
                "Compilation failed but libponyc " +
                "produced no error messages.")]
            end
          end
        else
          // The Program frees the string table in its _final, so take it
          // before pass_opt_free below.
          Program.create(AST(program_ast, @pass_opt_take_strtab(pass_opt)))
        end

    @module_done(pass_opt)
    @codegen_pass_cleanup(pass_opt)
    @pass_opt_free(pass_opt)
    res
