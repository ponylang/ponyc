use @stringtab_len[Pointer[U8] ref](table: Pointer[_StrTable] tag,
  string: Pointer[U8] tag, len: USize)

use @stringtab_find[Pointer[U8] ref](table: Pointer[_StrTable] tag,
  string: Pointer[U8] tag, len: USize)

use @stringtab_free[None](table: Pointer[_StrTable] tag)


primitive StringTab
  """
  Interns a string into a specific compilation's interned-string table.

  Each compilation owns its interned-string table, so interning a query name
  for an AST lookup must use that same table for the resulting pointer to
  match the names already interned in the AST. Pass the `strtab` carried by the
  `AST` you are querying.

  Interning can change the table, so don't do it while another actor uses the
  same program. `AST.get` and `AST.find_in_scope` only read the table.
  """
  fun apply(table: Pointer[_StrTable] tag, string: String box): String val =>
    """
    Interns the given string into the given table and returns a reference to the
    stored copy. The returned string lives as long as the table does.
    """
    let len = string.size()
    let str_ptr = string.cpointer()
    recover
      let ptr = @stringtab_len(table, str_ptr, len)
      String.from_cpointer(ptr, len)
    end

  fun _find(table: Pointer[_StrTable] tag, string: String box)
    : (String val | None)
  =>
    """
    The interned string for `string`, or `None` if the table doesn't have it.
    The program has no name like that then.
    """
    let len = string.size()
    let str_ptr = string.cpointer()
    recover
      let ptr = @stringtab_find(table, str_ptr, len)
      if ptr.is_null() then None else String.from_cpointer(ptr, len) end
    end
