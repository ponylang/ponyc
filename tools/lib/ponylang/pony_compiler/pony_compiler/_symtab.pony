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
use @symtab_get[NullablePointer[_Symbol]](
  symtab: Pointer[_Symtab] box,
  key: NullablePointer[_Symbol],
  index: Pointer[USize])
use @symtab_put[NullablePointer[_Symbol]](
  symtab: Pointer[_Symtab] ref,
  entry: NullablePointer[_Symbol])
use @symtab_putindex[None](
  symtab: Pointer[_Symtab] ref,
  entry: NullablePointer[_Symbol],
  index: USize)
use @symtab_size[USize](
  symtab: Pointer[_Symtab] box)
use @symtab_next[NullablePointer[_Symbol]](
  symtab: Pointer[_Symtab] box,
  i: Pointer[USize])

// use "debug"

struct _Symbol
  """
  Layout mirror of `struct symbol_t` in `src/libponyc/ast/symtab.h`; keep field
  order and types in sync or FFI reads will corrupt memory.

  typedef struct symbol_t
  {
    const char* name;
    ast_t* def;
    ast_t* nocase_def;
    sym_status_t status;
    size_t branch_count;
  } symbol_t;
  """
  let name: Pointer[U8] val = name.create()
  let def: Pointer[_AST] val = def.create()
  let nocase_def: Pointer[_AST] val = nocase_def.create()
  embed status: SymStatus = SymStatus
  let branch_count: USize = 0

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

// Values mirror `sym_status_t` in `src/libponyc/ast/symtab.h`; keep values in
// sync or FFI reads will misreport symbol status.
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
    var status = SymStatus.create()
    let ptr' =
      @symtab_find(
        ptr,
        name.cpointer(),
        NullablePointer[SymStatus](status))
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
      let ptr = @symtab_next(_table.ptr, addressof _i)
      try
        let symbol = ptr()?
        if not symbol.def.is_null() then
          let symbol_name = recover val String.copy_cstring(symbol.name) end
          _next = (symbol_name, AST(symbol.def, _table.strtab))
          return
        end
      else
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
