// use "debug"
use @module_init[Bool](opt: Pointer[_PassOpt] tag)
use @module_add_paths[None](
  paths: Pointer[U8] tag, opt: Pointer[_PassOpt] tag)
use @module_done[None](opt: Pointer[_PassOpt] tag)
use @module_name[Pointer[U8] val](ast: Pointer[_AST] box)
use @module_path[Pointer[U8] val](ast: Pointer[_AST] box)
use @module_qualified_name[Pointer[U8] val](ast: Pointer[_AST] box)

class val Module
  """
  Represents a pony module.
  """
  let ast: AST val
  let hygienic_id: String val
  let qualified_name: String val
  let path: String val
  // kept so the underlying AST is not lost; reaped when Program is GC'd
  let _program: Program val

  new val create(program: Program val, ast': AST) ? =>
    _program = program
    ast = ast'
    if ast.id() != TokenIds.tk_module() then error end
    let raw = ast.raw
    qualified_name =
      recover val String.copy_cstring(@module_qualified_name(raw)) end
    path = recover val String.copy_cstring(@module_path(raw)) end
    hygienic_id = recover val String.copy_cstring(@module_name(raw)) end

  fun val file(): (SourceFile val | None) =>
    """
    Returns the first SourceFile in this Module.
    """
    match ast.child()
    | let m_ast: AST =>
      try
        SourceFile.create(this._program, m_ast)?
      end
    end

  fun val files(): Iterator[SourceFile val] =>
    _SourceFileIter.create(_program, this)

  fun val find_file(path': String): (SourceFile val | None) =>
    """
    Find a file in this module by file path.
    """
    // Debug("trying to find file from: " + path')
    for f in files() do
      // Debug("checking: " +  f.file)
      if f.file == path' then
        // Debug("found file: " + path')
        return f
      end
    end

class _ModuleIter is Iterator[Module]
  var _module_ast: (AST val | None)
  let _program: Program val

  new ref create(program: Program val) =>
    _module_ast = program.ast.child()
    _program = program

  fun ref has_next(): Bool =>
    _module_ast isnt None

  fun ref next(): Module val ? =>
    let module_ast = _module_ast as AST
    _module_ast = module_ast.sibling()
    Module.create(_program, module_ast)?

struct _Package
  """
  Opaque handle to libponyc's module_t.
  """
