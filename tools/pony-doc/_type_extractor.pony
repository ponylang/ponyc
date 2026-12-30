use "collections"
use ast = "pony_compiler"
use @ast_is_enclosing_this_param[Bool](typeparam: Pointer[None] tag)
use @is_bare_cap_set[Bool](type_ast: Pointer[None] tag)

primitive _TypeExtractor
  """
  Converts an AST type node into a `DocType` IR value.

  The `module_map` parameter maps module AST pointer addresses to
  page names, used for resolving nominal type TQFNs via
  `definitions()`.
  """
  fun apply(
    type_ast: ast.AST box,
    module_map: Map[USize, String] val)
    : DocType
  =>
    match type_ast.id()
    | ast.TokenIds.tk_nominal() if @is_bare_cap_set(type_ast.raw) =>
      _capability_set(type_ast)
    | ast.TokenIds.tk_nominal() => _nominal(type_ast, module_map)
    | ast.TokenIds.tk_typealiasref() =>
      _type_alias_ref(type_ast, module_map)
    | ast.TokenIds.tk_typeparamref() => _type_param_ref(type_ast)
    | ast.TokenIds.tk_uniontype() =>
      _type_list(
        type_ast,
        module_map,
        {(types) => DocUnion(types) })
    | ast.TokenIds.tk_isecttype() =>
      _type_list(
        type_ast,
        module_map,
        {(types) => DocIntersection(types) })
    | ast.TokenIds.tk_tupletype() =>
      _type_list(
        type_ast,
        module_map,
        {(types) => DocTuple(types) })
    | ast.TokenIds.tk_arrow() => _arrow(type_ast, module_map)
    | ast.TokenIds.tk_thistype() => DocThis
    | ast.TokenIds.tk_iso() => _bare_capability(type_ast)
    | ast.TokenIds.tk_trn() => _bare_capability(type_ast)
    | ast.TokenIds.tk_ref() => DocCapability(type_ast.get_print())
    | ast.TokenIds.tk_val() => DocCapability(type_ast.get_print())
    | ast.TokenIds.tk_box() => DocCapability(type_ast.get_print())
    | ast.TokenIds.tk_tag() => DocCapability(type_ast.get_print())
    else
      // Unhandled token — should never happen in practice.
      // In practice, TK_LAMBDATYPE, TK_BARELAMBDATYPE, TK_FUNTYPE,
      // TK_DONTCARETYPE, TK_DISPATCHTHIS, and TK_DISPATCHTHIS_KEPT never
      // appear at this AST level.
      _Unreachable()
      DocCapability("unknown")
    end

  fun _bare_capability(type_ast: ast.AST box): DocCapability =>
    let eph =
      try
        if type_ast(0)?.id() == ast.TokenIds.tk_ephemeral() then "^" else "" end
      else
        ""
      end
    DocCapability(type_ast.get_print() + eph)

  fun _capability_set(type_ast: ast.AST box): DocCapability =>
    """
    Extracts a capability set without a type, such as the `#send` in
    `[A: #send]`. The compiler stores the set as the capability of a type in
    `builtin` that a program can't name.
    """
    try
      DocCapability(type_ast(3)?.get_print())
    else
      _Unreachable()
      DocCapability("unknown")
    end

  fun _nominal(
    type_ast: ast.AST box,
    module_map: Map[USize, String] val)
    : DocNominal
  =>
    """
    Extracts a `DocNominal` from a TK_NOMINAL AST node.

    Child access (post-REORDER): [0] module, [1] id, [2] type_args,
    [3] cap, [4] ephemeral.
    """
    try
      let id_node = type_ast(1)?

      // Display name uses nice_name (handles hygienic aliases).
      // Raw name uses token_value for private/anonymous detection.
      let display_name = id_node.nice_name()
      let raw_name = (id_node.token_value() as String)

      // Type args. The compiler adds one for the `this` of the method around a
      // lambda type, which isn't in the source.
      let targs_node = type_ast(2)?
      let args: Array[DocType] iso = recover iso Array[DocType] end
      var index: USize = 0
      for child in targs_node.children() do
        if (child.id() != ast.TokenIds.tk_none()) and
          (not _is_enclosing_this(type_ast, index))
        then
          args.push(apply(child, module_map))
        end
        index = index + 1
      end
      let type_args: Array[DocType] val = consume args

      // Cap (via doc_get_cap logic)
      let cap_node = type_ast(3)?
      let cap = _get_cap(cap_node)

      // Ephemeral
      let eph_node = type_ast(4)?
      let ephemeral: (String | None) =
        if eph_node.id() != ast.TokenIds.tk_none() then
          eph_node.get_print()
        else
          None
        end

      // Resolve TQFN: find definition, walk to TK_MODULE, look up name
      let tqfn = _resolve_tqfn(type_ast, module_map)

      DocNominal(
        display_name,
        tqfn,
        type_args,
        cap,
        ephemeral,
        Filter.is_private(raw_name),
        Filter.is_internal(raw_name))
    else
      DocNominal(
        "unknown",
        "",
        recover val Array[DocType] end,
        None,
        None,
        false,
        false)
    end

  fun _is_enclosing_this(nominal: ast.AST box, index: USize): Bool =>
    """
    Whether the type argument at `index` is the one that the compiler adds to a
    lambda type for the `this` of the method around it.
    """
    try
      let type_params = nominal.definitions()(0)?(1)?
      @ast_is_enclosing_this_param(type_params(index)?.raw)
    else
      false
    end

  fun _type_alias_ref(
    type_ast: ast.AST box,
    module_map: Map[USize, String] val)
    : DocNominal
  =>
    """
    Extracts a `DocNominal` from a TK_TYPEALIASREF AST node.

    Child access: [0] id, [1] type_args, [2] cap, [3] ephemeral.
    Unlike TK_NOMINAL, there is no module child so indices are shifted.
    """
    try
      let id_node = type_ast(0)?

      let display_name = id_node.nice_name()
      let raw_name = (id_node.token_value() as String)

      // Type args
      let targs_node = type_ast(1)?
      let args: Array[DocType] iso = recover iso Array[DocType] end
      for child in targs_node.children() do
        if child.id() != ast.TokenIds.tk_none() then
          args.push(apply(child, module_map))
        end
      end
      let type_args: Array[DocType] val = consume args

      // Cap
      let cap_node = type_ast(2)?
      let cap = _get_cap(cap_node)

      // Ephemeral
      let eph_node = type_ast(3)?
      let ephemeral: (String | None) =
        if eph_node.id() != ast.TokenIds.tk_none() then
          eph_node.get_print()
        else
          None
        end

      // Resolve TQFN via definition pointer
      let tqfn = _resolve_tqfn(type_ast, module_map)

      DocNominal(
        display_name,
        tqfn,
        type_args,
        cap,
        ephemeral,
        Filter.is_private(raw_name),
        Filter.is_internal(raw_name))
    else
      DocNominal(
        "unknown",
        "",
        recover val Array[DocType] end,
        None,
        None,
        false,
        false)
    end

  fun _type_param_ref(type_ast: ast.AST box): DocTypeParamRef =>
    """
    Extracts a `DocTypeParamRef` from a TK_TYPEPARAMREF AST node.

    Child access (post-REORDER): [0] id, [1] cap, [2] ephemeral.
    """
    try
      let id_node = type_ast(0)?
      let name = id_node.nice_name()

      let eph_node = type_ast(2)?
      let modifiers = _type_param_modifiers(type_ast)
      let ephemeral: (String | None) =
        if modifiers != "" then
          modifiers
        elseif eph_node.id() != ast.TokenIds.tk_none() then
          eph_node.get_print()
        else
          None
        end

      DocTypeParamRef(name, type_ast.explicit_capability(), ephemeral)
    else
      DocTypeParamRef("unknown", None, None)
    end

  fun _type_param_modifiers(type_ast: ast.AST box): String =>
    """
    The `!` and `^` in the compiler's text for a type parameter reference, in
    the order they apply. They're after the name and the capability, as in
    `A #send* !`. With `#send*` or `#any*` in the constraint, the child for the
    ephemerality doesn't have the `!` of an `A!`.
    """
    let modifiers = recover String end
    try
      for part in (type_ast.type_string() as String).split(" ").values() do
        if (part == "!") or (part == "^") then modifiers.append(part) end
      end
    end
    modifiers

  fun _type_list(
    type_ast: ast.AST box,
    module_map: Map[USize, String] val,
    builder: {(Array[DocType] val): DocType} val)
    : DocType
  =>
    """
    Extracts child types and wraps them via the builder
    function.
    """
    let result: Array[DocType] iso = recover iso Array[DocType] end
    for child in type_ast.children() do
      result.push(apply(child, module_map))
    end
    let types: Array[DocType] val = consume result
    builder(types)

  fun _arrow(
    type_ast: ast.AST box,
    module_map: Map[USize, String] val)
    : DocArrow
  =>
    """
    Extracts a `DocArrow` from a TK_ARROW AST node.

    Child access (post-REORDER): [0] left, [1] right.
    """
    try
      let left = apply(type_ast(0)?, module_map)
      let right = apply(type_ast(1)?, module_map)
      DocArrow(left, right, type_ast.viewpoint_modifiers())
    else
      DocArrow(DocThis, DocThis, [])
    end

  fun _resolve_tqfn(
    type_ast: ast.AST box,
    module_map: Map[USize, String] val)
    : String
  =>
    """
    Resolves the TQFN for a nominal type by finding its definition,
    walking up to the containing TK_MODULE, and looking up the
    module's page name in the map.
    """
    try
      let defs = type_ast.definitions()
      let target = defs(0)?
      // Walk up to the TK_MODULE
      var parent = target.parent()
      while true do
        match parent
        | let p: ast.AST =>
          if p.id() == ast.TokenIds.tk_module() then
            let mod_addr = p.raw.usize()
            let mod_name = module_map(mod_addr)?
            let type_name = (target(0)?.token_value() as String)
            return TQFN(mod_name, type_name)
          end
          parent = p.parent()
        else
          break
        end
      end
      ""
    else
      ""
    end

  fun get_cap(cap_node: ast.AST box): (String | None) =>
    """
    Returns the capability or capability set in `cap_node`, or `None` if it has
    neither.
    """
    _get_cap(cap_node)

  fun _get_cap(cap_node: ast.AST box): (String | None) =>
    match cap_node.id()
    | ast.TokenIds.tk_iso()
    | ast.TokenIds.tk_trn()
    | ast.TokenIds.tk_ref()
    | ast.TokenIds.tk_val()
    | ast.TokenIds.tk_box()
    | ast.TokenIds.tk_tag()
    | ast.TokenIds.tk_cap_read()
    | ast.TokenIds.tk_cap_send()
    | ast.TokenIds.tk_cap_share()
    | ast.TokenIds.tk_cap_alias()
    | ast.TokenIds.tk_cap_any()
    | ast.TokenIds.tk_cap_send_star()
    | ast.TokenIds.tk_cap_any_star() =>
      cap_node.get_print()
    else
      None
    end

  fun get_default_value(def_val: ast.AST box): (String | None) =>
    """
    Extracts the default value source text from a parameter's default
    AST node by reading it from the original source. This preserves
    the user's spelling (e.g. `ISize.max_value()`, `-1`) regardless of
    how the compiler transforms the AST.

    Does not use `source_span()` because resolved type references
    carry AST children whose positions point to the definition site,
    not the use site, which overflows the span past the actual
    expression.
    """
    if def_val.id() != ast.TokenIds.tk_none() then
      try
        let src = (def_val.source_contents() as String box)
        let start_offset = _pos_to_offset(src, def_val.position())?
        let term_offset = _find_expr_end(src, start_offset)?
        if term_offset > start_offset then
          recover val
            src.substring(
              ISize.from[USize](start_offset),
              ISize.from[USize](term_offset))
              .> strip()
          end
        end
      end
    end

  fun _find_expr_end(src: String box, from: USize): USize ? =>
    """
    Scan forward from byte offset `from` to find the boundary of a
    default value expression in a parameter list. Tracks balanced
    `()`, `[]`, and `{}` delimiters and skips string literals and line
    comments. Returns the byte offset of the first `,` or unmatched
    `)` at nesting depth zero.
    """
    var i = from
    var depth: USize = 0
    let size = src.size()
    while i < size do
      let c = src(i)?
      if c == '"' then
        i = _skip_string(src, i + 1, size)?
        continue
      end
      if (c == '/') and ((i + 1) < size) and (src(i + 1)? == '/') then
        while (i < size) and (src(i)? != '\n') do
          i = i + 1
        end
        continue
      end
      if (c == '(') or (c == '[') or (c == '{') then
        depth = depth + 1
      elseif (c == ']') or (c == '}') then
        if depth > 0 then depth = depth - 1 end
      elseif c == ')' then
        if depth == 0 then return i end
        depth = depth - 1
      elseif (c == ',') and (depth == 0) then
        return i
      end
      i = i + 1
    end
    error

  fun _skip_string(
    src: String box,
    from: USize,
    size: USize)
    : USize ?
  =>
    """
    Skip past a string literal body starting after the opening `"`.
    Handles both regular and triple-quoted strings. Returns the byte
    offset immediately after the closing quote(s).
    """
    var i = from
    if ((i + 1) < size) and (src(i)? == '"') and (src(i + 1)? == '"') then
      i = i + 2
      while (i + 2) < size do
        if (src(i)? == '"') and (src(i + 1)? == '"') and
          (src(i + 2)? == '"')
        then
          return i + 3
        end
        i = i + 1
      end
      return size
    end
    while (i < size) and (src(i)? != '"') do
      i = i + 1
    end
    if i < size then i + 1 else size end

  fun _pos_to_offset(
    src: String box,
    p: ast.Position)
    : USize ?
  =>
    if p.line() == 1 then
      p.column() - 1
    else
      let line_idx = src.find("\n" where nth = p.line() - 2)?
      line_idx.usize() + p.column()
    end
