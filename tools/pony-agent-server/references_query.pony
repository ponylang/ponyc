use "pony_compiler"

class val ReferenceHit
  """
  One reference to the queried target.
  """
  let file: String val
  let line: USize
  let kind: String val
  let enclosing_type: (String val | None)
  let enclosing_method: (String val | None)

  new val create(
    file': String val,
    line': USize,
    kind': String val,
    enclosing_type': (String val | None),
    enclosing_method': (String val | None))
  =>
    file = file'
    line = line'
    kind = kind'
    enclosing_type = enclosing_type'
    enclosing_method = enclosing_method'

class val ReferencesResult
  """
  All references to a type or one of its members.
  """
  let target: String val
  let target_kind: String val
  let target_line: USize
  let hits: Array[ReferenceHit val] val

  new val create(
    target': String val,
    target_kind': String val,
    target_line': USize,
    hits': Array[ReferenceHit val] val)
  =>
    target = target'
    target_kind = target_kind'
    target_line = target_line'
    hits = hits'

class ref _RefVisitor is ASTVisitor
  """
  Depth-first visitor that records every AST node resolving to the
  target definition. The target is identified by its underlying C AST
  pointer address (AST.eq/hash use pointer equality; Pony wrapper
  identity does not survive across AST navigation calls).
  """
  let _target_ptr: USize
  let _target_kind: String val
  let _file: String val
  let _hits: Array[ReferenceHit val] ref

  new ref create(
    target_ptr': USize,
    target_kind': String val,
    file': String val,
    hits': Array[ReferenceHit val] ref)
  =>
    _target_ptr = target_ptr'
    _target_kind = target_kind'
    _file = file'
    _hits = hits'

  fun ref visit(ast: AST box): VisitResult =>
    let id = ast.id()
    if _is_method_ref(id) then
      if (_target_kind == "method") and _resolves_to(ast) then
        _push(ast, "call")
      end
    elseif _is_field_ref(id) then
      if (_target_kind == "field") and _resolves_to(ast) then
        _push(ast, _read_or_write(ast))
      end
    elseif _is_type_ref(id) then
      if (_target_kind == "type") and _resolves_to(ast) then
        _push(ast, "type-use")
      end
    end
    Continue

  fun _is_method_ref(id: TokenId): Bool =>
    (id == TokenIds.tk_funref()) or
      (id == TokenIds.tk_beref()) or
      (id == TokenIds.tk_newref()) or
      (id == TokenIds.tk_newberef()) or
      (id == TokenIds.tk_funchain()) or
      (id == TokenIds.tk_bechain())

  fun _is_field_ref(id: TokenId): Bool =>
    (id == TokenIds.tk_fvarref()) or
      (id == TokenIds.tk_fletref()) or
      (id == TokenIds.tk_embedref())

  fun _is_type_ref(id: TokenId): Bool =>
    (id == TokenIds.tk_nominal()) or
      (id == TokenIds.tk_typeref()) or
      (id == TokenIds.tk_typealiasref())

  fun _resolves_to(ast: AST box): Bool =>
    for def in DefinitionResolver.resolve(ast).values() do
      if def.hash() == _target_ptr then
        return true
      end
    end
    false

  fun _read_or_write(ast: AST box): String val =>
    match \exhaustive\ ast.parent()
    | let p: AST box =>
      if p.id() == TokenIds.tk_assign() then
        match \exhaustive\ p.child()
        | let lhs: AST box =>
          if lhs == ast then
            return "write"
          end
        | None => None
        end
      end
    | None => None
    end
    "read"

  fun ref _push(ast: AST box, kind: String val) =>
    let etype: (String val | None) =
      match \exhaustive\ ASTHelpers.find_enclosing_type(ast)
      | let t: AST box =>
        try
          match t(0)?.token_value()
          | let s: String val => s
          else None
          end
        else
          None
        end
      | None => None
      end
    let emethod: (String val | None) =
      match \exhaustive\ ASTHelpers.find_enclosing_method(ast)
      | let m: AST box =>
        try
          match m(1)?.token_value()
          | let s: String val => s
          else None
          end
        else
          None
        end
      | None => None
      end
    _hits.push(
      ReferenceHit(_file, ast.line(), kind, etype, emethod))

primitive ReferencesQuery
  """
  Find every reference to a type or to one of its members.
  """

  fun _find_target_type(program: Program val, name: String val)
    : (AST box | String val | None)
  =>
    """
    Find a type definition by unqualified name. Unlike
    ASTHelpers.find_type_def, also finds type aliases, which
    TokenIds.is_entity excludes.
    """
    var found: (AST box | None) = None
    for mod in program.modules() do
      for f in mod.files() do
        var child: (AST box | None) = f.ast.child()
        while true do
          match \exhaustive\ child
          | let node: AST box =>
            let nid = node.id()
            if TokenIds.is_entity(nid) or (nid == TokenIds.tk_type()) then
              try
                let n = node(0)?.token_value() as String val
                if n == name then
                  match \exhaustive\ found
                  | let _: AST box =>
                    return "ambiguous type name: " + name +
                      " (found in multiple modules)"
                  | None =>
                    found = node
                  end
                end
              end
            end
            child = node.sibling()
          | None =>
            break
          end
        end
      end
    end
    found

  fun apply(
    session: CompileSession box,
    type_name: (String val | None),
    name: String val,
    module_filter: (String val | None))
    : (ReferencesResult val | String val)
  =>
    """
    With `type_name` None, finds type uses of the entity named `name`.
    With `type_name` set, finds references to the member `name` of that
    type, classified as call (methods), read/write (fields), or type-use.
    References are matched by resolved definition, so same-named members
    of other types never match.
    """
    let program =
      match \exhaustive\ session.program()
      | let p: Program val => p
      | None => return "no compiled program available"
      end

    var target: (AST box | None) = None
    var target_kind = "type"

    match \exhaustive\ type_name
    | None =>
      match \exhaustive\ _find_target_type(program, name)
      | let def: AST box =>
        target = def
      | let err: String val =>
        return err
      | None =>
        return "type not found: " + name
      end
    | let tname: String val =>
      let entity =
        match \exhaustive\ _find_target_type(program, tname)
        | let def: AST box => def
        | let err: String val => return err
        | None => return "type not found: " + tname
        end
      try
        let members = entity(4)?
        var child: (AST box | None) = members.child()
        var found = false
        while (not found) do
          match \exhaustive\ child
          | let node: AST box =>
            let nid = node.id()
            let is_method =
              (nid == TokenIds.tk_fun()) or
                (nid == TokenIds.tk_be()) or
                (nid == TokenIds.tk_new())
            let is_field =
              (nid == TokenIds.tk_fvar()) or
                (nid == TokenIds.tk_flet()) or
                (nid == TokenIds.tk_embed())
            if is_method or is_field then
              let mname: (String val | None) =
                try
                  let idx: USize = if is_method then 1 else 0 end
                  match node(idx)?.token_value()
                  | let s: String val => s
                  else None
                  end
                else
                  None
                end
              match \exhaustive\ mname
              | let mn: String val =>
                if mn == name then
                  target = node
                  target_kind = if is_method then "method" else "field" end
                  found = true
                end
              | None => None
              end
            end
            child = node.sibling()
          | None =>
            found = true
          end
        end
      else
        return "type has no member list: " + tname
      end
      if target is None then
        return "member not found: " + tname + "." + name
      end
    end

    let tgt =
      match \exhaustive\ target
      | let t: AST box => t
      | None => return "internal error: no target"
      end
    let tgt_ptr = tgt.hash()
    let tgt_line = tgt.line()

    let hits =
      recover val
        let arr = Array[ReferenceHit val]
        for mod in program.modules() do
          match \exhaustive\ module_filter
          | let mf: String val =>
            if (mod.qualified_name != mf) and (mod.path != mf) then
              continue
            end
          | None => None
          end
          for f in mod.files() do
            let visitor = _RefVisitor(tgt_ptr, target_kind, f.file, arr)
            f.ast.visit(visitor)
          end
        end
        arr
      end

    ReferencesResult(name, target_kind, tgt_line, hits)
