use "pony_compiler"

class val TypeAPIResult
  """
  A type's callable API at a given capability: which methods can be
  called, which cannot, available constructors, and implemented traits.
  """
  let type_name: String val
  let type_kind: String val
  let callable: Array[MethodInfo val] val
  let not_callable: Array[(MethodInfo val, String val)] val
  let constructors: Array[MethodInfo val] val
  let traits: Array[String val] val

  new val create(
    type_name': String val,
    type_kind': String val,
    callable': Array[MethodInfo val] val,
    not_callable': Array[(MethodInfo val, String val)] val,
    constructors': Array[MethodInfo val] val,
    traits': Array[String val] val)
  =>
    type_name = type_name'
    type_kind = type_kind'
    callable = callable'
    not_callable = not_callable'
    constructors = constructors'
    traits = traits'

// The capability that a receiver has, or `None` if it's behind a viewpoint that
// you can't read through.
type _Cap is (String val | None)

primitive TypeAPIQuery
  """
  Return the callable methods, uncallable methods, constructors, and
  traits for a type at a given capability. Accepts either a type name
  with explicit capability, or a file position. For a position, the type
  is the one that the expression there has.
  """

  fun from_type(
    session: CompileSession box,
    type_name: String val,
    cap: String val)
    : (TypeAPIResult val | String val)
  =>
    """
    Look up a type by name and return its API filtered by `cap`.
    For generic types like `Array[String]`, matches the base name.
    """
    if not _is_valid_cap(cap) then
      return "invalid capability: " + cap
    end

    let program =
      match \exhaustive\ session.program()
      | let p: Program val => p
      | None => return "no compiled program available"
      end

    let base_name = _base_type_name(type_name)
    if base_name.size() == 0 then
      return "cannot determine type name from: " + type_name
    end

    let type_ast =
      match \exhaustive\ ASTHelpers.find_type_def(program, base_name)
      | let t: AST box => t
      | let err: String val => return err
      | None => return "type not found: " + type_name
      end

    _build_result(type_ast, type_name, base_name, cap)

  fun from_position(
    session: CompileSession box,
    file: String val,
    line: USize,
    column: USize)
    : (TypeAPIResult val | String val)
  =>
    """
    Return the API of the type of the node at the given position, at the
    capability that a value of that type has when you call a method on it.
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

    let type_ast =
      match \exhaustive\ _get_type_ast(node)
      | let t: AST box => t
      | None =>
        return "no type information at position " +
          line.string() + ":" + column.string()
      end

    _result_from_type_ast(session, type_ast)

  fun _get_type_ast(node: AST box): (AST box | None) =>
    """
    The type of the node, or the node itself if it's a type.
    """
    match node.id()
    | TokenIds.tk_nominal()
    | TokenIds.tk_uniontype()
    | TokenIds.tk_isecttype() =>
      node
    else
      node.ast_type()
    end

  fun _result_from_type_ast(session: CompileSession box, type_ast: AST box)
    : (TypeAPIResult val | String val)
  =>
    match type_ast.id()
    | TokenIds.tk_nominal() | TokenIds.tk_arrow() =>
      _handle_nominal_type(session, type_ast)
    | TokenIds.tk_uniontype() =>
      _handle_union_type(session, type_ast)
    else
      "unsupported type kind: " + TokenIds.string(type_ast.id())
    end

  fun _handle_nominal_type(session: CompileSession box, type_ast: AST box)
    : (TypeAPIResult val | String val)
  =>
    let display =
      match type_ast.type_string()
      | let s: String val => s
      else "the type"
      end

    match \exhaustive\ _nominal_def_and_cap(session, type_ast)
    | ( let def: AST box,
        let base_name: String val,
        let cap: _Cap,
        let is_ephemeral: Bool )
    =>
      _build_result(def, display, base_name, cap, is_ephemeral)
    | let err: String val => err
    end

  fun _handle_union_type(session: CompileSession box, union_ast: AST box)
    : (TypeAPIResult val | String val)
  =>
    let type_str =
      match union_ast.type_string()
      | let s: String val => s
      else "unknown union"
      end

    let branches = Array[(String val, _Cap, Bool, AST box)]
    for branch in union_ast.children() do
      // You can only call a method that every member has, so a member can't be
      // left out.
      match \exhaustive\ _nominal_def_and_cap(session, branch)
      | ( let def: AST box,
          let name: String val,
          let cap: _Cap,
          let is_ephemeral: Bool )
      =>
        branches.push((name, cap, is_ephemeral, def))
      | let err: String val => return err + " in " + type_str
      end
    end

    let branch_methods = Array[Array[MethodInfo val] val]
    for (branch_name, _, _, branch_ast) in branches.values() do
      branch_methods.push(MethodEnumerator.methods(branch_ast, branch_name))
    end

    let callable = recover iso Array[MethodInfo val] end
    try
      for m in branch_methods(0)?.values() do
        if not _in_all_branches(m.name, branch_methods) then continue end

        if m.kind == "new" then continue end

        let method_caps = Array[String val]
        var only_behaviors = true
        for methods in branch_methods.values() do
          let method = _find_method_by_name(methods, m.name)?
          method_caps.push(method.receiver_cap)
          if method.kind != "be" then only_behaviors = false end
        end
        let method_cap =
          match \exhaustive\ _union_receiver_cap(method_caps)
          | let cap: String val => cap
          | None => continue
          end

        let receivers = Array[Receiver]
        for (_, cap, is_ephemeral, _) in branches.values() do
          match cap
          | let cap': String val =>
            receivers.push(Receiver(cap', is_ephemeral))
          | None if only_behaviors => receivers.push(Receiver("tag", false))
          end
        end
        if receivers.size() < branches.size() then continue end

        if _signatures_match(m.name, branch_methods) then
          let method = m.with_receiver_cap(method_cap)
          match \exhaustive\
            MethodEnumerator.call_conditions(receivers, method)
          | CantCall => None
          | let conditions: (CallConditions | None) =>
            callable.push(method.for_call(conditions, type_str))
          end
        elseif ReceiverRecovery.all_call_directly(receivers, method_cap) then
          callable.push(
            MethodInfo(
              m.name,
              "",
              recover val Array[ParamInfo val] end,
              "",
              false,
              m.kind,
              type_str))
        end
      end
    end

    TypeAPIResult(
      type_str,
      "union",
      consume callable,
      recover val Array[(MethodInfo val, String val)] end,
      recover val Array[MethodInfo val] end,
      recover val Array[String val] end)

  fun _nominal_def_and_cap(session: CompileSession box, type_ast: AST box)
    : ((AST box, String val, _Cap, Bool) | String val)
  =>
    """
    The definition, base name and capability of a nominal type or of a viewpoint
    that ends in one, and whether it has a `^`, or an error message. The
    capability of a viewpoint is the one that you get through it, or `None` if
    you can't read through it.
    """
    try
      var nominal = type_ast
      while nominal.id() == TokenIds.tk_arrow() do nominal = nominal(1)? end
      if nominal.id() != TokenIds.tk_nominal() then
        return "unsupported type kind: " + TokenIds.string(nominal.id())
      end

      // The compiler sets the definition in the names pass.
      let def = nominal.definitions()(0)?
      let base_name = nominal(1)?.token_value() as String
      let cap =
        match \exhaustive\ session.receiver_cap(type_ast)
        | TokenIds.tk_none() =>
          // Only a viewpoint can be without one.
          if type_ast.id() != TokenIds.tk_arrow() then error end
          None
        | let id: TokenId =>
          let cap_name = CapSubtyping.cap_string(id)
          if cap_name.size() == 0 then error end
          cap_name
        end
      let is_ephemeral =
        (type_ast.id() == TokenIds.tk_nominal()) and
        (type_ast(4)?.id() == TokenIds.tk_ephemeral())
      (def, base_name, cap, is_ephemeral)
    else
      "cannot resolve nominal type"
    end

  fun _build_result(
    type_ast: AST box,
    display_name: String val,
    base_name: String val,
    cap: _Cap,
    is_ephemeral: Bool = false)
    : TypeAPIResult val
  =>
    let all = MethodEnumerator.methods(type_ast, base_name)
    (let callable, let not_callable) =
      MethodEnumerator.callable_at(all, cap, is_ephemeral)
    let constructors = _extract_constructors(all)
    let traits = _extract_traits(type_ast)
    let kind = _type_kind(type_ast.id())

    TypeAPIResult(
      display_name,
      kind,
      callable,
      not_callable,
      constructors,
      traits)

  fun _extract_constructors(all: Array[MethodInfo val] val)
    : Array[MethodInfo val] val
  =>
    recover val
      let result = Array[MethodInfo val]
      for m in all.values() do
        if m.kind == "new" then result.push(m) end
      end
      result
    end

  fun _extract_traits(type_ast: AST box): Array[String val] val =>
    let result = Array[String val]
    try
      let provides = type_ast(3)?
      if provides.id() == TokenIds.tk_provides() then
        var child: (AST box | None) = provides.child()
        while true do
          match \exhaustive\ child
          | let c: AST box =>
            _collect_trait_names(c, result)
            child = c.sibling()
          | None => break
          end
        end
      end
    end
    let out = recover iso Array[String val](result.size()) end
    for s in result.values() do out.push(s) end
    consume out

  fun _collect_trait_names(
    node: (AST box | None),
    result: Array[String val] ref)
  =>
    match node
    | let ast: AST box =>
      match ast.id()
      | TokenIds.tk_nominal() =>
        match ast.type_string()
        | let s: String val =>
          result.push(s)
        else
          try
            let defs = ast.definitions()
            let def = defs(0)?
            match def(0)?.token_value()
            | let s: String val => result.push(s)
            end
          end
        end
      | TokenIds.tk_isecttype() | TokenIds.tk_uniontype() =>
        var child: (AST box | None) = ast.child()
        while true do
          match \exhaustive\ child
          | let c: AST box =>
            _collect_trait_names(c, result)
            child = c.sibling()
          | None => break
          end
        end
      end
    end

  fun _base_type_name(type_str: String val): String val =>
    var s = type_str

    // Strip all viewpoint prefixes ("this->", "A->")
    try
      let arrow = s.rfind("->")?
      s = s.trim((arrow + 2).usize())
    end

    // Union types are handled separately
    if try s(0)? == '(' else false end then
      return ""
    end

    // Base name ends at the first '[' or ' '
    var i: USize = 0
    while i < s.size() do
      try
        let c = s(i)?
        if (c == '[') or (c == ' ') then break end
      end
      i = i + 1
    end
    s.trim(0, i)

  fun _has_method_name(
    methods: Array[MethodInfo val] val,
    name: String val)
    : Bool
  =>
    for m in methods.values() do
      if m.name == name then return true end
    end
    false

  fun _find_method_by_name(
    methods: Array[MethodInfo val] val,
    name: String val)
    : MethodInfo val ?
  =>
    for m in methods.values() do
      if m.name == name then return m end
    end
    error

  fun _in_all_branches(
    name: String val,
    branch_callables: Array[Array[MethodInfo val] val])
    : Bool
  =>
    var i: USize = 1
    while i < branch_callables.size() do
      try
        if not _has_method_name(branch_callables(i)?, name) then
          return false
        end
      else
        return false
      end
      i = i + 1
    end
    true

  fun _union_receiver_cap(caps: Array[String val] box): (String val | None) =>
    """
    The receiver capability that a call on a union needs, if its members'
    methods need `caps`: the one that works for each of them. `None` if there
    isn't one, as for `ref` and `val`.
    """
    for cap in caps.values() do
      var works = true
      for other in caps.values() do
        if
          (cap != other) and
          not CapSubtyping.is_sub_ephemeral(cap, true, other, false)
        then
          works = false
        end
      end
      if works then return cap end
    end
    None

  fun _signatures_match(
    name: String val,
    branch_callables: Array[Array[MethodInfo val] val])
    : Bool
  =>
    if branch_callables.size() <= 1 then return true end
    try
      let first =
        _find_method_by_name(branch_callables(0)?, name)?
      var i: USize = 1
      while i < branch_callables.size() do
        let other =
          _find_method_by_name(branch_callables(i)?, name)?
        if first.return_type != other.return_type then
          return false
        end
        if first.is_partial != other.is_partial then
          return false
        end
        if first.params.size() != other.params.size() then
          return false
        end
        var j: USize = 0
        while j < first.params.size() do
          if first.params(j)?.param_type !=
            other.params(j)?.param_type
          then
            return false
          end
          j = j + 1
        end
        i = i + 1
      end
      true
    else
      false
    end

  fun _is_valid_cap(cap: String val): Bool =>
    match cap
    | "iso" | "trn" | "ref" | "val" | "box" | "tag" => true
    else false
    end

  fun _type_kind(token_id: TokenId): String val =>
    match token_id
    | TokenIds.tk_class() => "class"
    | TokenIds.tk_actor() => "actor"
    | TokenIds.tk_primitive() => "primitive"
    | TokenIds.tk_trait() => "trait"
    | TokenIds.tk_interface() => "interface"
    | TokenIds.tk_struct() => "struct"
    else ""
    end
