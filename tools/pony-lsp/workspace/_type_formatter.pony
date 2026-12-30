use "pony_compiler"
use @is_bare_cap_set[Bool](type_node: Pointer[None] tag)

primitive _TypeFormatter
  """
  Pure AST-to-string type formatting utilities shared across LSP features.
  """

  fun extract_type(type_node: AST box): String =>
    """
    Extract type information from a type node.
    """
    let node_id = type_node.id()
    match node_id
    | TokenIds.tk_nominal() if @is_bare_cap_set(type_node.raw) =>
      // A capability set without a type, such as the `#send` in `[A: #send]`
      try
        extract_capability(type_node(3)?.id()) +
          _extract_ephemeral(type_node, 4)
      else
        "?"
      end
    | TokenIds.tk_nominal() =>
      // Nominal type
      try
        let num_children = type_node.num_children()
        if num_children > 1 then
          let type_id = type_node(1)?
          // Lambda literals become anonymous classes with hygienic IDs (e.g.
          // "$0"). The human-readable form (e.g. "{(): String val}") is stored
          // as the nice_name on the definition's first child, matching what
          // ast_print_type does in C.
          let base_name: String =
            try
              let def = type_node.definitions()(0)?
              let def_name = def.apply(0)?
              if def_name.id() == TokenIds.tk_id() then
                def_name.nice_name()
              else
                error
              end
            else
              if type_id.id() == TokenIds.tk_id() then
                type_id.token_value() as String
              else
                extract_type(type_id)
              end
            end

          // Check for type arguments. Those of an anonymous type aren't in the
          // source. The compiler passes on the type parameters around it.
          let is_anonymous =
            try (type_id.token_value() as String).at("$") else false end
          let type_args_str =
            match
              _find_child_by_type(
                type_node,
                TokenIds.tk_typeargs(),
                2)
            | let ta: AST box if not is_anonymous => _extract_typeargs(ta)
            else
              ""
            end

          // Check for capability
          var capability_str: String = ""
          var idx: USize = 2
          while idx < num_children do
            try
              let child = type_node(idx)?
              let cap = extract_capability(child.id())
              if cap != "" then
                capability_str = cap
                break
              end
            end
            idx = idx + 1
          end

          let cap_str =
            if capability_str.size() > 0 then
              " " + capability_str
            else
              ""
            end
          base_name + type_args_str + cap_str + _extract_ephemeral(type_node, 4)
        else
          "?"
        end
      else
        "?"
      end
    | TokenIds.tk_typealiasref() =>
      // Type alias reference: children are (id, typeargs, cap, eph)
      try
        let num_children = type_node.num_children()
        let type_id = type_node(0)?
        let base_name =
          if type_id.id() == TokenIds.tk_id() then
            type_id.token_value() as String
          else
            extract_type(type_id)
          end

        // Check for type arguments at child(1)
        let type_args_str =
          match \exhaustive\
            _find_child_by_type(
              type_node,
              TokenIds.tk_typeargs(),
              1)
          | let ta: AST box => _extract_typeargs(ta)
          | None => ""
          end

        // Check for capability starting at child(2)
        var capability_str: String = ""
        var idx: USize = 2
        while idx < num_children do
          try
            let child = type_node(idx)?
            let cap = extract_capability(child.id())
            if cap != "" then
              capability_str = cap
              break
            end
          end
          idx = idx + 1
        end

        let cap_str =
          if capability_str.size() > 0 then
            " " + capability_str
          else
            ""
          end
        base_name + type_args_str + cap_str + _extract_ephemeral(type_node, 3)
      else
        "?"
      end
    | TokenIds.tk_id() =>
      // Direct ID node
      try
        type_node.token_value() as String
      else
        "?"
      end
    | TokenIds.tk_typeparamref() =>
      // Type parameter reference
      try
        let child = type_node(0)?
        let name =
          if child.id() == TokenIds.tk_id() then
            child.nice_name()
          else
            type_node.token_value() as String
          end
        let capability =
          match type_node.explicit_capability()
          | let cap: String => " " + cap
          else
            ""
          end
        let modifiers = _type_param_modifiers(type_node)
        name + capability +
          if modifiers == "" then
            _extract_ephemeral(type_node, 2)
          else
            modifiers
          end
      else
        try
          type_node.token_value() as String
        else
          "?"
        end
      end
    | TokenIds.tk_uniontype() =>
      // Union type: (Type1 | Type2 | Type3)
      _extract_composite_type(type_node, " | ")
    | TokenIds.tk_isecttype() =>
      // Intersection type
      _extract_composite_type(type_node, " & ")
    | TokenIds.tk_tupletype() =>
      // Tuple type: (Type1, Type2, Type3)
      _extract_composite_type(type_node, ", ")
    | TokenIds.tk_arrow() =>
      // Arrow type: left->right
      try
        let left_node = type_node(0)?
        let left =
          if left_node.id() == TokenIds.tk_arrow() then
            // `->` is right-associative, so a viewpoint on the left needs them.
            "(" + extract_type(left_node) + ")"
          else
            extract_type(left_node)
          end
        _with_modifiers(
          type_node, left + "->" + extract_type(type_node(1)?))
      else
        "?"
      end
    | TokenIds.tk_thistype() => "this"
    | TokenIds.tk_dispatchthis() =>
      try
        "this(" + extract_type(type_node(0)?) + ")"
      else
        "?"
      end
    | TokenIds.tk_dispatchthis_kept() =>
      try
        "this(.> " + extract_type(type_node(0)?) + ")"
      else
        "?"
      end
    else
      let cap = extract_capability(node_id)
      if cap.size() > 0 then
        cap + _extract_ephemeral(type_node, 0)
      else
        // For other type node types
        TokenIds.string(node_id)
      end
    end

  fun _with_modifiers(arrow: AST box, text: String): String =>
    """
    Add the modifiers that apply to the whole of `arrow` to `text`, which is the
    text of `arrow` without them. Each one goes after its own parentheses, as in
    `((A->B)!)^`. `print_type` in `src/libponyc/ast/ast.c` uses this layout, and
    the types should read the same here as in a compiler error.
    """
    var result = text
    for modifier in arrow.viewpoint_modifiers().values() do
      let space = if (modifier == "^") or (modifier == "!") then "" else " " end
      result = "(" + result + ")" + space + modifier
    end
    result

  fun _type_param_modifiers(type_node: AST box): String =>
    """
    Return the `!` and `^` in the compiler's text for a type parameter
    reference, in the order they apply. They're after the name and the
    capability, as in `A #send* !`. With `#send*` or `#any*` in the constraint,
    the child for the ephemerality doesn't have the `!` of an `A!`.
    """
    let modifiers = recover String end
    try
      for part in (type_node.type_string() as String).split(" ").values() do
        if (part == "!") or (part == "^") then modifiers.append(part) end
      end
    end
    modifiers

  fun _extract_ephemeral(type_node: AST box, idx: USize): String =>
    """
    Return the `^` or `!` of a type, which is its child at `idx`, or an empty
    string if it has none.
    """
    try
      let node = type_node(idx)?
      if node.id() == TokenIds.tk_none() then "" else node.get_print() end
    else
      ""
    end

  fun extract_capability(node_id: I32): String =>
    """
    Return the source text of a capability or a capability set, or an empty
    string for any other token ID.
    """
    match node_id
    | TokenIds.tk_iso() => "iso"
    | TokenIds.tk_trn() => "trn"
    | TokenIds.tk_ref() => "ref"
    | TokenIds.tk_val() => "val"
    | TokenIds.tk_box() => "box"
    | TokenIds.tk_tag() => "tag"
    | TokenIds.tk_cap_read() => "#read"
    | TokenIds.tk_cap_send() => "#send"
    | TokenIds.tk_cap_share() => "#share"
    | TokenIds.tk_cap_alias() => "#alias"
    | TokenIds.tk_cap_any() => "#any"
    | TokenIds.tk_cap_send_star() => "#send*"
    | TokenIds.tk_cap_any_star() => "#any*"
    else
      ""
    end

  fun extract_type_params(type_params: AST box): String =>
    """
    Extract type parameters from typeparams node.
    """
    let type_param_strs = Array[String]
    for type_param in type_params.children() do
      try type_param_strs.push(extract_type_param(type_param)?) end
    end
    if type_param_strs.size() > 0 then
      "[" + ", ".join(type_param_strs.values()) + "]"
    else
      ""
    end

  fun extract_type_param(type_param: AST box): String ? =>
    """
    Return the name of a type parameter with its constraint and its default.
    """
    let id = type_param(0)?
    if id.id() != TokenIds.tk_id() then error end
    let name = id.nice_name()
    // Without a written constraint, a type parameter is its own.
    let constraint = try extract_type(type_param(1)?) else name end
    let default_type = extract_default(type_param)
    name + if constraint != name then ": " + constraint else "" end +
      if default_type != "" then " = " + default_type else "" end

  fun extract_default(param: AST box): String =>
    """
    Return the source text of the default of a parameter or a type parameter, or
    an empty string if it has none. The text is `...` if it has more than one
    line or can't be read. It is also `...` for a parameter of a partial
    application on an intersection, if the default is that of another member's
    method and isn't written at the parameter.

    In a method that a type inherits from a generic trait, this is the text in
    the trait, with the names of the trait's type parameters.
    """
    // Child 2 is the default of both.
    if try param(2)?.id() == TokenIds.tk_none() else true end then
      return ""
    end
    try
      let id = param(0)?
      let source = id.source_contents() as String box
      let pos = id.position()
      DefaultValueSource(source, pos.line(), pos.column()) as String
    else
      "..."
    end

  fun _extract_typeargs(typeargs_node: AST box): String =>
    """
    Extract type arguments from a tk_typeargs node.
    """
    let arg_strs = Array[String]
    for arg in typeargs_node.children() do
      arg_strs.push(extract_type(arg))
    end
    if arg_strs.size() > 0 then
      "[" + ", ".join(arg_strs.values()) + "]"
    else
      ""
    end

  fun _extract_composite_type(
    type_node: AST box,
    separator: String): String
  =>
    """
    Extract composite types (union, intersection, tuple) by recursively
    extracting children.
    """
    let type_strs = Array[String]
    for child in type_node.children() do
      type_strs.push(extract_type(child))
    end
    if type_strs.size() > 0 then
      "(" + separator.join(type_strs.values()) + ")"
    else
      "?"
    end

  fun _find_child_by_type(
    ast: AST box,
    token_id: I32,
    start_index: USize = 0): (AST box | None)
  =>
    """
    Search for a child node with a specific token type.
    """
    var idx = start_index
    while idx < ast.num_children() do
      try
        let child = ast(idx)?
        if child.id() == token_id then
          return child
        end
      end
      idx = idx + 1
    end
    None
