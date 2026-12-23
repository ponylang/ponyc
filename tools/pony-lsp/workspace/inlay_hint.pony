use ".."
use "json"
use "pony_compiler"

primitive InlayHints
  """
  Collects inlay hints for a file. Three kinds of hints are emitted:
  - Inferred type hints on let/var/field declarations with no type annotation.
  - Capability hints on type annotations where the capability is absent from
    source (including function parameter types, generic type arguments, union,
    and tuple members).
  - Receiver capability and return type hints on fun declarations.
  """
  fun collect(
    file': SourceFile val,
    range: (None | (I64, I64, I64, I64)) = None): Array[JSONValue]
  =>
    """
    Returns all inlay hints for the file, optionally filtered to range
    (start_line, start_char, end_line, end_char) in 0-based LSP coordinates.
    """
    let collector =
      _InlayHintCollector.create(range, Columns(file'.ast))
    file'.ast.visit(collector)
    collector.hints()

class ref _InlayHintCollector is ASTVisitor
  """
  AST visitor that collects inlay hints for a single module. Walks
  let/var/field declarations and function nodes, emitting hints for
  inferred types, missing capability annotations, and implicit receiver
  capabilities.
  """
  let _hints: Array[JSONValue] ref
  let _range: (None | (I64, I64, I64, I64))
  let _columns: Columns
  var _cursor_line: USize
  var _cursor_line_start: USize

  new ref create(
    range: (None | (I64, I64, I64, I64)),
    columns: Columns)
  =>
    _hints = Array[JSONValue].create()
    _range = range
    _columns = columns
    _cursor_line = 1
    _cursor_line_start = 0

  fun ref visit(node: AST box): VisitResult =>
    """
    Dispatches let/var/field/embed nodes to the type hint handler and fun nodes
    to the receiver cap, parameter type, and return type hint handlers.
    Behaviours (be) and constructors (new) are excluded: be has no receiver cap
    or return type, and new always returns the constructed type which is
    unambiguous. Parameter hints are emitted inside _try_add_return_type_hint
    rather than directly here to preserve the forward-cursor invariant.

    Invariant: nodes must be visited in non-decreasing source line order
    for _byte_offset's forward-only cursor to work correctly. This holds
    because AST.children() reorders children into source order for class,
    fun, and other compound nodes, AST.visit() skips the default arguments
    that the compiler copied into calls, and _add_nominal_hints processes
    each outer type name before its type arguments (which always appear later
    in source). A change to any of these would silently produce missing hints
    via the error path in _byte_offset.
    """
    match node.id()
    | TokenIds.tk_let() | TokenIds.tk_var()
    | TokenIds.tk_flet() | TokenIds.tk_fvar() | TokenIds.tk_embed() =>
      _try_add_hint(node)
    | TokenIds.tk_fun() =>
      _try_add_receiver_cap_hint(node)
      _try_add_return_type_hint(node)
    end
    Continue

  fun ref _try_add_hint(node: AST box) =>
    """
    Handles a let/var/field declaration. If the declaration has no type
    annotation, emits a hint showing the full inferred type. If it has a
    partial annotation (missing capability), delegates to _add_nominal_hints.
    """
    try
      let id_node = node(0)?
      if id_node.id() != TokenIds.tk_id() then
        return
      end

      let name = id_node.token_value() as String
      if name.size() == 0 then
        return
      end
      if name(0)? == '$' then
        return
      end

      let line = id_node.line()
      let col = id_node.pos()
      if (line == 0) or (col == 0) then
        return
      end

      let src = id_node.source_contents() as String box
      let after_name = _byte_offset(src, line, col)? + name.size()
      if InlayHintSource.has_annotation(src, after_name) then
        _add_nominal_hints(node(1)?, src)
      else
        let type_str = node.ast_type_string() as String
        let hint_line = (line - 1).i64()
        let hint_byte = ((col - 1) + name.size()).i64()
        _push_hint(hint_line, hint_byte, ": " + type_str)
      end
    end

  fun ref _add_nominal_hints(type_node: AST box, src: String box) =>
    """
    Recursively walks a type annotation AST and adds capability hints for
    each nominal type that lacks an explicit capability in source.
    The outer nominal is processed before its type args so that
    _byte_offset's forward cursor is never asked to go backward: the outer
    type name is always at an earlier (or equal) source line than its type
    arguments.
    """
    match type_node.id()
    | TokenIds.tk_nominal() =>
      _add_one_nominal_hint(type_node, src)
      try
        let targs = type_node(2)?
        for child in targs.children() do
          if child.id() != TokenIds.tk_none() then
            _add_nominal_hints(child, src)
          end
        end
      end
    | TokenIds.tk_uniontype()
    | TokenIds.tk_isecttype()
    | TokenIds.tk_tupletype() =>
      for child in type_node.children() do
        _add_nominal_hints(child, src)
      end
    // TODO: unhandled type forms (no hints produced):
    // tk_arrow, tk_lambdatype, tk_barelambdatype, tk_typeparamref, tk_funtype
    end

  fun ref _add_one_nominal_hint(nominal: AST box, src: String box) =>
    """
    Checks whether a tk_nominal type annotation has an explicit capability
    in source. If not, pushes a capability hint right after the type's source
    span (name + optional type args).
    """
    try
      let id_node = nominal(1)?
      if id_node.id() != TokenIds.tk_id() then
        return
      end

      let name = id_node.token_value() as String
      let line = id_node.line()
      let col = id_node.pos()
      if (line == 0) or (col == 0) then
        return
      end

      let name_off = _byte_offset(src, line, col)?
      // Position guard: if the character at the claimed position does not
      // match the type name's first byte, the AST position is stale (e.g.
      // a nominal type nested inside a tk_lambdatype annotation reports the
      // column of the enclosing ':' separator instead of the type name).
      // Fail closed on any access error.
      try
        if src(name_off)? != name(0)? then
          return
        end
        if _is_ident_char(src(name_off + name.size())?) then
          return
        end
      else
        return
      end
      var j = name_off + name.size()
      var j_line = line
      var j_col = col + name.size()

      let targs = nominal(2)?
      var has_targs = false
      for child in targs.children() do
        if child.id() != TokenIds.tk_none() then
          has_targs = true
          break
        end
      end

      if has_targs then
        (j, j_line, j_col) =
          InlayHintSource.scan_past_brackets(src, j, j_line, j_col)?
      end

      let hint_j_line = j_line
      let hint_j_col = j_col

      if InlayHintSource.has_explicit_cap_after(src, j) then
        return
      end

      let cap_node = nominal(3)?
      // Skip non-concrete caps (cap sets like #read, #any, or tk_none).
      let cap_id = cap_node.id()
      if not _is_concrete_cap(cap_id) then
        return
      end

      let cap_str = cap_node.get_print()
      _push_hint((hint_j_line - 1).i64(), (hint_j_col - 1).i64(), " " + cap_str)
    end

  fun ref _try_add_return_type_hint(node: AST box) =>
    """
    After typechecking, child(4) always contains the return type (inferred
    or explicit). Source scanning distinguishes the two cases.

    Parameter type hints are emitted here, between the scan_to_close_paren
    call and the return-type handling, so the forward cursor advances through
    param positions before reaching the return type position.
    """
    try
      let id_node = node(1)?
      if id_node.id() != TokenIds.tk_id() then
        return
      end

      let name = id_node.token_value() as String
      let line = id_node.line()
      let col = id_node.pos()
      if (line == 0) or (col == 0) then
        return
      end

      let src = id_node.source_contents() as String box
      let name_off = _byte_offset(src, line, col)?
      // A synthetic method (e.g. eq/ne appended by add_comparable on
      // primitives) inherits its source position from a different node.
      // Verify first char and that the following byte is not an identifier
      // character (distinguishing e.g. "ne" at the start of "new"). Any
      // error here means the position is stale — skip the method.
      try
        if src(name_off)? != name(0)? then
          return
        end
        if _is_ident_char(src(name_off + name.size())?) then
          return
        end
      else
        return
      end
      let start = name_off + name.size()
      var hint_line: USize = 0
      var hint_col: USize = 0
      var close_j: USize = 0
      (close_j, hint_line, hint_col) =
        InlayHintSource.scan_to_close_paren(
          src, start, line, col + name.size())?

      _try_add_param_hints(node, src)

      if InlayHintSource.has_explicit_return_type(src, close_j)? then
        _add_nominal_hints(node(4)?, src)
      else
        let type_str = node(4)?.type_string() as String
        // hint_col is the 1-based column after ')'. _push_hint counts from 0,
        // so the position immediately after ')' is hint_col - 1.
        _push_hint(
          (hint_line - 1).i64(),
          (hint_col - 1).i64(),
          ": " + type_str)
      end
    end

  fun ref _try_add_param_hints(node: AST box, src: String box) =>
    """
    Emits capability hints for each function parameter's type annotation.
    Called from _try_add_return_type_hint, after scan_to_close_paren has
    computed the close-paren position (a non-cursor operation) and before
    the return type is processed. This ordering keeps the forward cursor
    invariant: params always precede the return type in source.
    """
    try
      for param in node(3)?.children() do
        _try_add_one_param_hint(param, src)
      end
    end

  fun ref _try_add_one_param_hint(param: AST box, src: String box) =>
    """
    Delegates a single parameter's type annotation to _add_nominal_hints,
    which recurses through nominal, union, tuple, and intersection forms to
    emit capability hints for each type name that lacks an explicit capability
    in source.
    """
    try
      let type_node = param(1)?
      if type_node.id() == TokenIds.tk_none() then
        return
      end
      _add_nominal_hints(type_node, src)
    end

  fun ref _try_add_receiver_cap_hint(node: AST box) =>
    """
    Emits a receiver capability hint after 'fun' when no explicit capability
    keyword appears between 'fun' and the function name in source. Synthetic
    compiler-generated methods (e.g. eq/ne from add_comparable on primitives)
    are filtered by checking that the source character at the claimed position
    matches the method name — synthetic methods inherit a stale position that
    points into a different method's name.
    """
    try
      let cap_node = node(0)?
      // Skip non-concrete caps (cap sets like #read, #any, or tk_none).
      let cap_id = cap_node.id()
      if not _is_concrete_cap(cap_id) then
        return
      end
      let id_node = node(1)?
      if id_node.id() != TokenIds.tk_id() then
        return
      end

      let name = id_node.token_value() as String
      let line = id_node.line()
      let col = id_node.pos()
      if (line == 0) or (col < 3) then
        // col < 3 guards the USize subtraction below: col - 2 would underflow
        // for col 0 (no source location) or col 1-2 (impossible in valid Pony).
        return
      end

      let src = id_node.source_contents() as String box
      let name_start = _byte_offset(src, line, col)?
      // Same synthetic method guard as _try_add_return_type_hint: verify
      // first char and trailing non-identifier byte. Fail closed on error.
      try
        if src(name_start)? != name(0)? then
          return
        end
        if _is_ident_char(src(name_start + name.size())?) then
          return
        end
      else
        return
      end
      if InlayHintSource.has_explicit_receiver_cap(src, name_start) then
        return
      end
      // col is the 1-based column of the function name. _push_hint counts
      // from 0, so the space before the name is at col - 2
      // (0-based name start = col - 1; one before that = col - 2).
      _push_hint((line - 1).i64(), (col - 2).i64(), " " + cap_node.get_print())
    end

  fun ref _byte_offset(src: String box, l: USize, col: USize): USize ? =>
    """
    Converts a 1-based (line, col) to a 0-based byte offset, scanning
    forward from the cursor rather than from byte 0 on each call.
    Total cost across all calls during a forward AST walk is O(file_size).
    Precondition: l must be >= _cursor_line. All callers must visit source
    positions in non-decreasing line order; calling with a line earlier than
    the current cursor errors.
    """
    if l < _cursor_line then
      error
    end

    var j = _cursor_line_start
    var j_line = _cursor_line
    while j_line < l do
      j = src.find("\n", j.isize())?.usize() + 1
      j_line = j_line + 1
    end
    _cursor_line = j_line
    _cursor_line_start = j
    j + (col - 1)

  fun ref hints(): Array[JSONValue] =>
    _hints

  fun ref _push_hint(hint_line: I64, hint_byte: I64, label: String) =>
    """
    Appends a hint with the given label after `hint_byte` bytes of `hint_line`,
    skipping it if it falls outside _range. Lines are 0-based.
    """
    match _range
    | (let sl: I64, _, let el: I64, _) =>
      if (hint_line < sl) or (hint_line > el) then return end
    end
    let hint_char =
      _columns.units(
        USize.from[I64](hint_line + 1),
        USize.from[I64](hint_byte)).i64()
    match _range
    | (let sl: I64, let sc: I64, let el: I64, let ec: I64) =>
      if (hint_line == sl) and (hint_char < sc) then return end
      if (hint_line == el) and (hint_char >= ec) then return end
    end
    _hints.push(
      JSONObject
        .update(
          "position",
          JSONObject
            .update("line", hint_line)
            .update("character", hint_char))
        .update("label", label)
        .update("kind", I64(1)))

  fun _is_concrete_cap(id: I32): Bool =>
    """
    Returns true if id is one of the six concrete capability token IDs
    (iso, trn, ref, val, box, tag). Returns false for cap sets (#read,
    #any, etc.) and tk_none.
    """
    (id == TokenIds.tk_iso()) or (id == TokenIds.tk_trn()) or
      (id == TokenIds.tk_ref()) or (id == TokenIds.tk_val()) or
      (id == TokenIds.tk_box()) or (id == TokenIds.tk_tag())

  fun _is_ident_char(c: U8): Bool =>
    ((c >= 'a') and (c <= 'z')) or ((c >= 'A') and (c <= 'Z')) or
      ((c >= '0') and (c <= '9')) or (c == '_')
