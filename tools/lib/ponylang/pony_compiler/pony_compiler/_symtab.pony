use @symtab_new[Pointer[_Symtab] ref]()
use @symtab_free[None](
  symtab: Pointer[_Symtab] tag)
use @symtab_add[Bool](
  symtab: Pointer[_Symtab] ref,
  name: Pointer[U8] tag,
  def: Pointer[_AST] box,
  status: I32,
  strtab: Pointer[_StrTable] tag)
use @symtab_find[Pointer[_AST] val](
  symtab: Pointer[_Symtab] box,
  name: Pointer[U8] tag,
  status: NullablePointer[SymStatus])
use @symtab_init[None](
  symtab: Pointer[_Symtab] ref, size: USize)
use @symtab_destroy[None](
  symtab: Pointer[_Symtab] ref)
use @symtab_optimize[None](
  symtab: Pointer[_Symtab] ref)
use @symtab_size[USize](
  symtab: Pointer[_Symtab] box)
use @symtab_next[Pointer[_Symbol]](
  symtab: Pointer[_Symtab] box,
  i: Pointer[USize])
use @symbol_name[Pointer[U8] val](symbol: Pointer[_Symbol] tag)
use @symbol_def[Pointer[_AST] val](symbol: Pointer[_Symbol] tag)

// use "debug"

primitive _Symbol
  """
  Opaque handle to libponyc's symbol_t.
  """

struct _Symtab
  """
  Stub for the C-level symbol table struct.
  """

struct SymStatus
  """
  Status of a symbol in a scope's symbol table.
  """
  var status: I32 = SymStati.none()

  new ref create() => None

  fun box string(): String =>
    match status
    | SymStati.none() => "NONE"
    | SymStati.nocase() => "NO_CASE"
    | SymStati.defined() => "DEFINED"
    | SymStati.undefined() => "UNDEFINED"
    | SymStati.consumed() => "CONSUMED"
    | SymStati.consumed_same_expr() =>
      "CONSUMED_SAME_EXPR"
    | SymStati.ffidecl() => "FFIDECL"
    | SymStati.err() => "ERROR"
    | SymStati.undefined_consumed() => "UNDEFINED_CONSUMED"
    | SymStati.undefined_consumed_same_expr() => "UNDEFINED_CONSUMED_SAME_EXPR"
    else
      "IMPOSSIBLE"
    end

// `sym_status_t` in `src/libponyc/ast/symtab.h` has the same values. If the two
// differ, these names are wrong for a status from there.
primitive SymStati
  """
  Symbol status constants for `SymStatus`.
  """
  fun none(): I32 => 0
  fun nocase(): I32 => 1
  fun defined(): I32 => 2
  fun undefined(): I32 => 3
  fun consumed(): I32 => 4
  fun consumed_same_expr(): I32 => 5
  fun ffidecl(): I32 => 6
  fun err(): I32 => 7
  fun undefined_consumed(): I32 => 8
  fun undefined_consumed_same_expr(): I32 => 9

class ref SymbolTable
  """
  Pony wrapper around the C-level symbol table.
  """
  let ptr: Pointer[_Symtab]
  // Interned-string table of the owning compilation,
  // carried so AST nodes looked up here can be wrapped
  // with the same table (see AST.strtab).
  let strtab: Pointer[_StrTable] tag
  let _owned_alloc: Bool

  new from_pointer(
    ptr': Pointer[_Symtab],
    strtab': Pointer[_StrTable] tag)
  =>
    ptr = ptr'
    strtab = strtab'
    _owned_alloc = false

  new iso create(
    strtab': Pointer[_StrTable] tag,
    size': USize = 0)
  =>
    ptr = @symtab_new()
    @symtab_init(ptr, size')
    strtab = strtab'
    _owned_alloc = true

  fun box apply(name: String box): (AST | None) =>
    let ptr' =
      @symtab_find(
        ptr,
        name.cpointer(),
        NullablePointer[SymStatus].none())
    if ptr'.is_null() then
      None
    else
      AST(ptr', strtab)
    end

  fun box size(): USize =>
    """
    Raw entry count of the underlying C symbol table, including internal
    status-only and case-folding entries that `iter()` skips.
    """
    @symtab_size(ptr)

  fun box _final() =>
    if _owned_alloc then
      @symtab_free(ptr)
    end

  fun iter(): Iterator[(String, AST)] =>
    _SymbolTableIter[this->SymbolTable](this)

  fun debug(): String val =>
    var s = recover val String() end
    for (name, definition) in this.iter() do
      s = s + name + ": " +
        definition.debug() + ", "
    end
    s

// TODO: reason about Iterator element types.
// They should actually be `(S->String, S->AST)`
// but the capabilities don't allow for that
// unless we redesign all of the AST creation.
class _SymbolTableIter[S: SymbolTable #read]
  is Iterator[(String, AST)]
  let _table: S
  var _i: USize
  var _next: ((String, AST) | None)

  new create(table: S) =>
    _table = table
    _i = -1 // HASHMAP_BEGIN
    _next = None
    _advance()

  fun ref _advance() =>
    _next = None
    while true do
      let symbol = @symtab_next(_table.ptr, addressof _i)
      if symbol.is_null() then return end
      let def = @symbol_def(symbol)
      if not def.is_null() then
        let name = recover val String.copy_cstring(@symbol_name(symbol)) end
        _next = (name, AST(def, _table.strtab))
        return
      end
    end

  fun has_next(): Bool =>
    _next isnt None

  fun ref next(): (String, AST) ? =>
    match _next
    | (let n: String, let d: AST) =>
      _advance()
      (n, d)
    else
      error
    end
