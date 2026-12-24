use "lib:ponyc-standalone"
use "lib:z" if not windows
use "lib:c++" if osx
use "files"


use @program_load[Pointer[_AST] val](
  path: Pointer[U8] tag, opt: Pointer[_PassOpt] tag)

use @printf[None](s: Pointer[U8] tag, ...)

// `verbosity_level` in `src/libponyc/pass/pass.h` has the same values. If the
// two differ, the number that this library passes means another level there.
type VerbosityLevel is
  ( VerbosityQuiet
  | VerbosityMinimal
  | VerbosityInfo
  | VerbosityToolInfo
  | VerbosityAll )

primitive VerbosityQuiet
  """
  No output.
  """
  fun apply(): I32 => 0

primitive VerbosityMinimal
  """
  Minimal output.
  """
  fun apply(): I32 => 1

primitive VerbosityInfo
  """
  Informational output.
  """
  fun apply(): I32 => 2

primitive VerbosityToolInfo
  """
  Tool-level informational output.
  """
  fun apply(): I32 => 3

primitive VerbosityAll
  """
  All output.
  """
  fun apply(): I32 => 4

class val Program
  """
  A compiled Pony program, wrapping the underlying AST.
  """
  let ast: AST
  // _final can't read through `ast`, so it frees the AST and string table
  // through these pointers.
  let _raw: Pointer[_AST] val
  let _strtab: Pointer[_StrTable] tag

  new val create(ast': AST) =>
    ast = ast'
    _raw = ast'.raw
    _strtab = ast'.strtab

  fun val module(): (Module | None) =>
    """
    The module representing the source directory.
    """
    match ast.child()
    | let p_ast: AST =>
      try
        Module.create(this, p_ast)?
      end
    end

  fun val modules(): Iterator[Module] =>
    """
    Source directory is always the first module.
    Second is builtin.
    The rest is still unknown to me.
    """
    _ModuleIter.create(this)

  fun val apply(module': String): Module ? =>
    let module_ast =
      ast.find_in_scope(module') as AST
    Module.create(this, module_ast)?

  fun _final() =>
    // The Program owns the AST and its interned-string table. Free the table
    // after the AST, because the AST references its strings.
    if not _raw.is_null() then
      @ast_free(_raw)
    end
    if not _strtab.is_null() then
      @stringtab_free(_strtab)
    end
