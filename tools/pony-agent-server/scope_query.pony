use "pony_compiler"

class val ScopeEntry
  """
  One name visible at a source position. When `accessible` is false,
  `reason` explains why the name cannot be used (typically because it
  is blocked by a recover expression).
  """
  let name: String val
  let type_string: String val
  let kind: String val
  let accessible: Bool
  let reason: (String val | None)

  new val create(
    name': String val,
    type_string': String val,
    kind': String val,
    accessible': Bool = true,
    reason': (String val | None) = None)
  =>
    name = name'
    type_string = type_string'
    kind = kind'
    accessible = accessible'
    reason = reason'

class val ScopeResult
  """
  Every name reachable from a source position, annotated with
  recover-block accessibility.
  """
  let entries: Array[ScopeEntry val] val
  let in_recover: Bool

  new val create(
    entries': Array[ScopeEntry val] iso,
    in_recover': Bool)
  =>
    entries = consume entries'
    in_recover = in_recover'

primitive ScopeQuery
  """
  Collect every name visible at a source position and determine
  whether each is accessible given the recover-block context.
  """

  fun apply(
    session: CompileSession box,
    file: String val,
    line: USize,
    column: USize)
    : (ScopeResult val | String val)
  =>
    """
    Return the scope at the given position, or a string describing
    why the lookup failed.
    """
    let program =
      match \exhaustive\ session.program()
      | let p: Program val => p
      | None => return "no compiled program available"
      end

    let source_file =
      match \exhaustive\ ASTHelpers.find_file(program, file)
      | let f: SourceFile val => f
      | None => return "file not found in compiled program: " + file
      end

    let index = source_file.create_position_index()

    let node =
      match \exhaustive\ index.find_node_at(line, column)
      | let n: AST box => n
      | None => return "no AST node at position " +
          line.string() + ":" + column.string()
      end

    let in_recover = ASTHelpers.in_recover_block(node)
    let recover_node: (AST box | None) =
      if in_recover then
        ASTHelpers.find_enclosing_recover(node)
      else
        None
      end

    let entries = recover iso Array[ScopeEntry val] end
    let seen = Array[String val]

    var current: (AST box | None) = node
    while true do
      match \exhaustive\ current
      | let ast: AST box =>
        if ast.has_scope() then
          match ast.symbol_table()
          | let st: SymbolTable =>
            for (sym_name, def) in st.iter() do
              try if sym_name(0)? == '$' then continue end end
              // `get` follows the compiler's lookup. It returns another
              // definition if a nearer scope shadows `def`, and it skips what a
              // constructor declares when `node` is in a field initialiser
              // copied into it.
              match node.get(sym_name)
              | let found: AST if found == def => None
              else
                continue
              end

              // The compiler also puts the declaration of an FFI function in
              // the scope of an `ifdef` clause that calls it.
              if seen.contains(sym_name
                where predicate = {(a, b) => a == b })
              then continue end
              seen.push(sym_name)

              let kind = _classify(def)
              let type_str = _type_string_for(def)
              (let accessible, let reason) =
                _accessibility(session, def, kind, recover_node, node)
              entries.push(
                ScopeEntry(
                  sym_name, type_str, kind, accessible, reason))
            end
          end
        end
        current = ast.parent()
      | None => break
      end
    end

    ScopeResult(consume entries, in_recover)

  fun _classify(def: AST box): String val =>
    match def.id()
    | TokenIds.tk_let() | TokenIds.tk_var() =>
      if def.literal_field_def() isnt None then
        "field"
      else
        "local"
      end
    | TokenIds.tk_match_capture() => "local"
    | TokenIds.tk_flet() | TokenIds.tk_fvar()
    | TokenIds.tk_embed() => "field"
    | TokenIds.tk_param() => "parameter"
    | TokenIds.tk_class() | TokenIds.tk_actor()
    | TokenIds.tk_primitive() | TokenIds.tk_struct()
    | TokenIds.tk_trait() | TokenIds.tk_interface()
    | TokenIds.tk_type() => "type"
    | TokenIds.tk_fun() | TokenIds.tk_be()
    | TokenIds.tk_new() | TokenIds.tk_methodgroup() => "method"
    | TokenIds.tk_typeparam() => "typeparam"
    else
      "other"
    end

  fun _type_string_for(def: AST box): String val =>
    match def.id()
    | TokenIds.tk_let() | TokenIds.tk_var()
    | TokenIds.tk_match_capture() =>
      match def.ast_type_string()
      | let s: String val => s
      else ""
      end
    | TokenIds.tk_flet() | TokenIds.tk_fvar() | TokenIds.tk_embed() =>
      try
        match def(1)?.type_string()
        | let s: String val => s
        else ""
        end
      else
        ""
      end
    | TokenIds.tk_param() =>
      try
        match def(1)?.type_string()
        | let s: String val => s
        else ""
        end
      else
        ""
      end
    else
      ""
    end

  fun _accessibility(
    session: CompileSession box,
    def: AST box,
    kind: String val,
    recover_node: (AST box | None),
    node: AST box)
    : (Bool, (String val | None))
  =>
    let enclosing =
      match \exhaustive\ recover_node
      | let rn: AST box => rn
      | None => return (true, None)
      end

    // Only value bindings need the sendability check
    let is_literal_field = def.literal_field_def() isnt None
    if (kind != "local") and (kind != "parameter") and (kind != "field") and
      (not is_literal_field)
    then
      return (true, None)
    end

    if ASTHelpers.is_inside(def, enclosing) then return (true, None) end

    if (kind == "field") and (not is_literal_field) then
      match _field_access(def, enclosing)
      | let access: Bool => return (access, None)
      | let reason: String val => return (false, reason)
      end
    end

    match def.ast_type()
    | let type_ast: AST box =>
      // `node` can be in an `iftype` that makes the type sendable.
      if session.is_sendable(type_ast, node) then
        (true, None)
      else
        let cap = _cap(type_ast)
        if cap.size() > 0 then
          (false, cap + " not accessible in recover block")
        else
          (false, "not accessible in recover block")
        end
      end
    else
      (true, None)
    end

  fun _field_access(field: AST box, recover_node: AST box)
    : (Bool | String val | None)
  =>
    """
    Return `true` if you can read `field` in the block because of what `this` is
    there, or the reason why you can't. Return `None` if that depends on whether
    the type of the field is sendable.

    `expr_this` and `expr_fieldref` in `src/libponyc/expr/reference.c` have
    these rules.
    """
    if _in_default_argument(recover_node) then
      return "a default argument can't use this"
    end

    match ASTHelpers.find_enclosing_method(recover_node)
    | let method: AST box if method.id() == TokenIds.tk_fun() =>
      try
        match method(0)?.id()
        | TokenIds.tk_at() => return "a bare method has no this"
        | TokenIds.tk_tag() => return "this is tag in recover block"
        | TokenIds.tk_val() | TokenIds.tk_iso() => return true
        | TokenIds.tk_box() if _is_restricted_final(method)? =>
          return _field_access_in_final(field)
        end
      end
    end
    None

  fun _field_access_in_final(field: AST box): (Bool | String val | None) =>
    """
    The answer of `_field_access` in the `_final` of a class or a trait. It can
    only read a field with the type of a primitive or a `Pointer`, which is a
    `tag` there.
    """
    try
      let type_def = _type_def(field)?
      if type_def.id() == TokenIds.tk_primitive() then return None end
      if (type_def(0)?.token_value() as String) == "Pointer" then
        return true
      end
    end
    "a class's _final can't read this field"

  fun _in_default_argument(node: AST box): Bool =>
    var current = node
    while true do
      match \exhaustive\ current.parent()
      | let parent: AST =>
        match parent.id()
        | TokenIds.tk_param() => return true
        | TokenIds.tk_members() => return false
        end
        current = parent
      | None => return false
      end
    end
    false

  fun _is_restricted_final(method: AST box): Bool ? =>
    """
    Whether `method` is the `_final` of a class or a trait. The objects that its
    fields refer to can be gone when it runs.
    """
    if (method(1)?.token_value() as String) != "_final" then return false end
    match (ASTHelpers.find_enclosing_type(method) as AST box).id()
    | TokenIds.tk_class() | TokenIds.tk_trait() => true
    else
      false
    end

  fun _type_def(field: AST box): AST ? =>
    """
    The definition of the type of `field`. For an alias, it's the one of the
    type that it's for. That gives an error if it's a type parameter of the
    alias, although the compiler accepts `type P[A] is A` with a primitive.
    """
    var def = (field.ast_type() as AST).definitions()(0)?
    while def.id() == TokenIds.tk_type() do
      def = def(3)?(0)?.definitions()(0)?
    end
    def

  fun _cap(type_ast: AST box): String val =>
    """
    Return the capability of a type. For a type without one of its own, such as
    a union, a tuple, a viewpoint, or an alias that is written without one,
    return an empty string.
    """
    let index: USize =
      match type_ast.id()
      | TokenIds.tk_nominal() => 3
      | TokenIds.tk_typeparamref() => 1
      | TokenIds.tk_typealiasref() => 2
      else
        return ""
      end
    try
      let cap = type_ast(index)?
      if cap.id() != TokenIds.tk_none() then return cap.get_print() end
    end
    ""
