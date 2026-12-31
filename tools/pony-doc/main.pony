use "cli"
use "files"
use "path:../lib/ponylang/pony_compiler/"
use ast = "pony_compiler"

use @get_compiler_exe_directory[Bool](
  output_path: Pointer[U8] tag,
  argv0: Pointer[U8] tag)
use @ponyint_pool_alloc_size[Pointer[U8] val](size: USize)
use @ponyint_pool_free_size[None](
  size: USize, p: Pointer[U8] tag)
use @use_compiler_stack_size[None]()

actor Main
  """
  CLI entry point for pony-doc. Parses command-line arguments, compiles the
  target module, extracts the documentation IR, and generates output via
  the selected backend (MkDocs, Starlight, or Info).
  """
  new create(env: Env) =>
    let cs =
      try
        CommandSpec.leaf(
          "pony-doc",
          "Generate documentation for Pony modules",
          [
            OptionSpec.string(
              "output",
              "Output directory"
              where short' = 'o', default' = ".")?
            OptionSpec.string_seq(
              "external",
              "External modules: include (default), link, or omit")?
            OptionSpec.string_seq(
              "corral-dir",
              "Read DIR/corral.json. Defaults to link for web, omit for Info")?
            OptionSpec.string(
              "backend",
              "Output backend: mkdocs, starlight, or info"
              where short' = 'b', default' = "mkdocs")?
            OptionSpec.bool(
              "strict-links",
              "Fail on unresolved API links in docstrings"
              where default' = false)?
            OptionSpec.bool(
              "include-private",
              "Include private types and methods"
              where default' = false)?
            OptionSpec.bool(
              "version",
              "Print version and exit"
              where short' = 'V', default' = false)?
          ],
          [
            ArgSpec.string(
              "module-dir",
              "Module directory to document (default: CWD)"
              where default' = ".")?
          ])? .> add_help()?
      else
        env.err.print("internal error: invalid command spec")
        env.exitcode(1)
        return
      end

    let cmd =
      match \exhaustive\ CommandParser(cs).parse(env.args, env.vars)
      | let c: Command => c
      | let ch: CommandHelp =>
        ch.print_help(env.out)
        return
      | let se: SyntaxError =>
        env.err.print(se.string())
        env.exitcode(1)
        return
      end

    // Handle --version
    if cmd.option("version").bool() then
      env.out.print("pony-doc " + Version())
      return
    end

    // Get target module directory
    let target_dir = cmd.arg("module-dir").string()

    // Get output directory
    let output_dir_path = cmd.option("output").string()

    // Get include_private flag
    let include_private = cmd.option("include-private").bool()

    // Get backend
    let backend_name = cmd.option("backend").string()
    let backend: Backend val =
      match backend_name
      | "mkdocs" => MkDocsBackend
      | "starlight" => StarlightBackend
      | "info" => InfoBackend
      else
        env.err.print(
          "error: unknown backend '" + backend_name +
            "' (expected 'mkdocs', 'starlight', or 'info')")
        env.exitcode(1)
        return
      end

    // Build module search paths
    let argv0 = try env.args(0)? else "" end
    let installation = _installation_paths(argv0)
    let module_paths = _build_module_paths(env.vars, installation)

    // Compile the target module
    let file_auth = FileAuth(env.root)
    let target_fp = FilePath(file_auth, target_dir)

    let corral =
      try _single(cmd.option("corral-dir"))?
      else
        env.err.print("error: --corral-dir requires one nonempty directory")
        env.exitcode(1)
        return
      end
    let policy =
      try _single(cmd.option("external"))?
      else
        env.err.print("error: --external requires one nonempty mode")
        env.exitcode(1)
        return
      end
    let capabilities = backend.capabilities()
    let external: BackendCapability =
      match policy
      | "" if corral == "" => ExternalInclude
      | "" if capabilities.contains(ExternalLink) => ExternalLink
      | "" => ExternalOmit
      | "link" => ExternalLink
      | "include" => ExternalInclude
      | "omit" => ExternalOmit
      else
        env.err.print("error: --external must be link, include, or omit")
        env.exitcode(1)
        return
      end
    if not capabilities.contains(external) then
      env.err.print(
        "error: --backend " + backend_name + " does not support --external " +
          policy)
      env.exitcode(1)
      return
    end
    let project =
      if corral != "" then
        let dir = FilePath(file_auth, corral)
        match \exhaustive\ _Corral(dir, installation, external)
        | let message: String =>
          env.err.print("error: " + message)
          env.exitcode(1)
          return
        | let p: _Project => p
        end
      elseif external isnt ExternalInclude then
        try
          _Project.directory(
            target_fp.canonical()?.path, installation, external is ExternalLink)
        else
          env.err.print("error: cannot open module directory " + target_dir)
          env.exitcode(1)
          return
        end
      end

    match \exhaustive\ ast.Compiler.compile(
      target_fp where module_search_paths = module_paths,
      limit = ast.PassTraits)
    | let program: ast.Program val =>
      // Extract documentation IR
      let doc_program = Extractor._extract(program, include_private, project)
      let output_fp = FilePath(file_auth, output_dir_path)
      if project isnt None then
        if doc_program.modules.size() == 0 then
          env.err.print("error: no loaded packages listed in corral.json")
          env.exitcode(1)
          return
        end
        if (backend_name == "mkdocs") and (external isnt ExternalInclude) then
          let path =
            try MkDocsBackend._docs_dir(output_fp, doc_program.name)?
            else
              env.err.print("error: invalid MkDocs output directory")
              env.exitcode(1)
              return
            end
          if path.exists() then
            env.err.print(
              "error: " + path.path + " already exists. Use a fresh output " +
              "directory to avoid publishing old pages with MkDocs.")
            env.exitcode(1)
            return
          end
        end
      end

      if cmd.option("strict-links").bool() then
        let missing = _CheckLinks(doc_program, include_private)
        if missing.size() > 0 then
          for message in missing.values() do env.err.print(message) end
          env.exitcode(1)
          return
        end
      end

      // Generate output
      try
        backend.generate(doc_program, output_fp, include_private)?
        match backend_name
        | "info" =>
          env.out.print(
            "Documentation generated: " +
              output_dir_path + "/" + doc_program.name + ".info")
        | "starlight" =>
          env.out.print(
            "Documentation generated in " +
              output_dir_path + "/" + doc_program.name + "-starlight/")
        else
          env.out.print(
            "Documentation generated in " +
              output_dir_path + "/" + doc_program.name + "-docs/")
        end
      else
        env.err.print("error: failed to write documentation output")
        env.exitcode(1)
      end
    | let errors: Array[ast.Error] val =>
      env.err.print("error: compilation failed")
      for err in errors.values() do
        env.err.print("  " + err.msg)
      end
      env.exitcode(1)
    end

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    @use_compiler_stack_size()

  fun _single(option: Option): String ? =>
    // A string option with an empty default loses the distinction between
    // an omitted argument and an empty argument from a shell variable.
    let values = option.string_seq()
    if values.size() == 0 then return "" end
    if (values.size() != 1) or (values(0)? == "") then error end
    values(0)?

  fun _installation_paths(argv0: String): Array[String] val =>
    recover val
      let paths = Array[String]
      match _find_exe_directory(argv0)
      | let dir: String =>
        paths.push(Path.join(dir, "../packages"))
        paths.push(Path.join(dir, "../../packages"))
      end
      paths
    end

  fun _build_module_paths(
    vars: (Array[String val] val | None),
    installation: Array[String] val)
    : Array[String] val
  =>
    let extra = _get_ponypath_entries(vars)
    recover val
      Array[String]
        .> concat(installation.values())
        .> concat(extra.values())
    end

  fun _get_ponypath_entries(
    vars: (Array[String val] val | None))
    : Array[String val] val
  =>
    """
    Extract PONYPATH entries as an array of paths.
    """
    match vars
    | let env_vars: Array[String val] val =>
      for pair in env_vars.values() do
        if pair.at("PONYPATH=") then
          let pony_path: String val =
            pair.substring(ISize(9))
          return Path.split_list(pony_path)
        end
      end
    end
    recover val Array[String val] end

  fun _find_exe_directory(argv0: String val): (String val | None) =>
    """
    Find the directory containing the currently running executable
    using the same platform-specific mechanism as ponyc.
    """
    let buf_size: USize = 4096
    let buf = @ponyint_pool_alloc_size(buf_size)
    if @get_compiler_exe_directory(buf, argv0.cstring())
    then
      let result =
        recover val
          String.copy_cstring(buf)
        end
      @ponyint_pool_free_size(buf_size, buf)
      result
    else
      @ponyint_pool_free_size(buf_size, buf)
      None
    end
