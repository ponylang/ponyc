use ".."
use "collections"
use "pony_compiler"

primitive _ResolveASTTarget
  """
  Resolves a name to a target. A shared argument name can refer to several
  parameter declarations. For an AST node the result is `None` if:
  - the node is a literal (tk_true/false/int/float/string)
  - the node is a synthetic newref inside a same-position tk_call
    (desugared type-literal expressions such as `None`)
  - the node is a reference, and its definition can't be found
  """
  fun apply(name: _NameAtCursor): (_ReferenceTarget | None) =>
    """
    A query from a shared label starts with every parameter it supplies.
    A query from one declaration stays with that parameter.
    """
    match \exhaustive\ name
    | let arg: _NamedArgument =>
      _ReferenceTarget(arg.parameter) .> _add_declarations(arg.parameters)
    | let node: AST box => _resolve(node)
    end

  fun _resolve(node: AST box): (_ReferenceTarget | None) =>
    """
    Return the definition that `node` is or refers to, or None if it has none.
    """
    let nid = node.id()

    // Literals have no referenceable identity.
    if (nid == TokenIds.tk_true()) or (nid == TokenIds.tk_false()) or
      (nid == TokenIds.tk_int()) or (nid == TokenIds.tk_float()) or
      (nid == TokenIds.tk_string())
    then
      return None
    end

    // Synthetic tk_newref inside a tk_call at the same position (desugared
    // type-literal expressions such as `None`) have no referenceable identity.
    if nid == TokenIds.tk_newref() then
      try
        let par = node.parent() as AST box
        if (par.id() == TokenIds.tk_call()) and
          (par.position() == node.position())
        then
          return None
        end
      end
    end

    // When the cursor lands on the name identifier of an entity declaration
    // (tk_class, tk_actor, etc.) or type parameter declaration (tk_typeparam),
    // promote to the enclosing node so that references (which resolve to
    // tk_class or tk_typeparam, not their tk_id child) are found by the walker.
    let node' =
      if nid == TokenIds.tk_id() then
        try
          let par = node.parent() as AST box
          match par.id()
          | TokenIds.tk_class()
          | TokenIds.tk_actor()
          | TokenIds.tk_struct()
          | TokenIds.tk_primitive()
          | TokenIds.tk_trait()
          | TokenIds.tk_interface()
          | TokenIds.tk_type()
          | TokenIds.tk_typeparam() =>
            par
          else
            node
          end
        else
          node
        end
      else
        node
      end

    try return _ReferenceTarget(node'.definitions()(0)?) end
    if _is_reference(node'.id()) then
      None
    else
      // If the node has no definitions it IS the definition.
      _ReferenceTarget(node')
    end

  fun _is_reference(id: TokenId): Bool =>
    match id
    | TokenIds.tk_funref() | TokenIds.tk_beref()
    | TokenIds.tk_newref() | TokenIds.tk_newberef()
    | TokenIds.tk_funchain() | TokenIds.tk_bechain()
    | TokenIds.tk_funapp() | TokenIds.tk_beapp() | TokenIds.tk_newapp()
    | TokenIds.tk_fvarref() | TokenIds.tk_fletref() | TokenIds.tk_embedref()
    | TokenIds.tk_varref() | TokenIds.tk_letref() | TokenIds.tk_paramref()
    | TokenIds.tk_reference() | TokenIds.tk_typeref() | TokenIds.tk_nominal()
    | TokenIds.tk_typeparamref() | TokenIds.tk_typealiasref() => true
    else
      false
    end

class ref _ReferenceTarget
  """
  The definition that references are collected for. A specialized method has all
  of its versions as its declarations. For a rename, the methods that have to
  have the same name are declarations too. See `join_same_named`.
  """
  let declarations: Array[AST] = Array[AST]
  let _capture_reads: Array[AST] = Array[AST]

  new ref create(definition: AST box) =>
    var method = _written(AST(definition.raw, definition.strtab))
    try
      let parent = method.parent() as AST
      if parent.id() == TokenIds.tk_methodgroup() then method = parent end
    end
    declarations.concat(Members.versions(method).values())

  fun tag _written(definition: AST): AST =>
    """
    If `definition` is a method that a type inherits, return the method in the
    trait or interface where it is written. Otherwise return `definition`. A
    type can inherit only some versions of a specialized method, so its copies
    can't be used to find the others.
    """
    match Members.entity_of(definition)
    | let entity: AST =>
      for provider in _providers(entity).values() do
        for member in Members(provider).values() do
          if
            (not member.is_inherited_code()) and
            _is_copy(member, definition)
          then
            return member
          end
        end
      end
    end
    definition

  fun tag _providers(entity: AST): Array[AST] =>
    """
    Return `entity` and all types that it provides, also through other types.
    """
    let result = Array[AST]
    let entities = [entity]
    try
      while entities.size() > 0 do
        let next = entities.pop()?
        if result.contains(next, {(a, b) => a == b }) then continue end
        result.push(next)
        entities.concat(TypeHierarchy._provides_defs(next(3)?).values())
      end
    end
    result

  fun tag _is_copy(a: AST box, b: AST box): Bool =>
    """
    Return whether one of `a` and `b` is a copy of the other. The compiler
    copies a method into each type that inherits it.
    """
    if a == b then return true end
    // The compiler puts the methods that it adds, such as the constructor of an
    // object literal, at the position of something else. So compare the names.
    if
      (a.id() != b.id()) or
      (a.position() != b.position()) or
      (_name(a) != _name(b))
    then
      return false
    end
    match (a.source_file(), b.source_file())
    | (let file_a: String val, let file_b: String val) => file_a == file_b
    else
      false
    end

  fun tag _name(definition: AST box): String =>
    let node = ASTIdentifier.identifier_node(definition)
    if node.id() == TokenIds.tk_id() then node.nice_name() else "" end

  fun ref join_bindings(visit: {(ASTVisitor ref)} box, rename: Bool): Bool =>
    """
    Join a capture without an initializer to the variable or field it captures.
    For rename, also join parameters that share a name at a call or across
    versions of a method. A lambda can capture one of those parameters.
    Return false if an assignment requires the name of a parameter.
    """
    try
      let decl = declarations(0)?
      match decl.id()
      | TokenIds.tk_let() | TokenIds.tk_var() | TokenIds.tk_param()
      | TokenIds.tk_fvar() | TokenIds.tk_flet() | TokenIds.tk_embed()
      | TokenIds.tk_match_capture() => None
      else
        return true
      end
      let groups = _BindingGroups(_name(decl), rename, _capture_reads)
      visit(SkipUnwrittenTypes(groups))
      _join_groups(groups.groups)
      for param in groups.fixed.values() do
        if is_declaration(param) then return false end
      end
    end
    true

  fun is_capture_read(decl: AST box): Bool =>
    """
    Return whether the declaration also reads the variable it captures.
    """
    for field in _capture_reads.values() do
      if _is_copy(field, decl) then return true end
    end
    false

  fun has_parameter(): Bool =>
    for declaration in declarations.values() do
      if declaration.id() == TokenIds.tk_param() then return true end
    end
    false

  fun named_arguments(call: AST box): Array[_NamedArgument] =>
    """
    Return the names in the call that refer to a parameter of this target.
    """
    let result = Array[_NamedArgument]
    for arg in _NamedArguments(call).values() do
      for param in arg.parameters.values() do
        if is_declaration(param) then
          result.push(arg)
          break
        end
      end
    end
    result

  fun ref join_versions(visit: {(ASTVisitor ref)} box) =>
    """
    Add the versions of a specialized method that are written in other types.
    A type can inherit some versions of a method and have others of its own. All
    of them have to have the same name. `visit` visits the files to look in.
    """
    if not _is_method() then return end
    var count: USize = 0
    while count < declarations.size() do
      count = declarations.size()
      visit(_VersionJoiner(this))
    end

  fun ref join_same_named(modules: Map[String, ModuleState] box) =>
    """
    Add the methods that have to have the same name. Because of an `is`, those
    are the methods that override the method, those that it overrides, and the
    other versions of each. If a type gets a method from two traits, the methods
    of both have to have the same name, even if neither overrides the other. The
    methods that one call can run have to have the same name too, such as those
    of the members of a union. `modules` are the packages to look in.
    """
    if not _is_method() then return end
    // Each group has the methods with the name that one type writes, or gets
    // from a type that it provides, or those that one call can run.
    let groups = Array[Array[AST]]
    try
      let name = _name(declarations(0)?)
      for state in modules.values() do
        match state.module()
        | let module: Module =>
          for file in module.files() do
            for entity in file.ast.children() do
              if TokenIds.is_entity(entity.id()) then
                let group = _methods_named(name, entity)
                if group.size() > 1 then groups.push(group) end
              end
            end
          end
        end
      end
      _WorkspaceWalk(modules, _SharedCallCollector(this, name, groups))
    end
    _join_groups(groups)

  fun ref _join_groups(groups: Array[Array[AST]]) =>
    // The iterator visits declarations added during the loop. Each can
    // link the target to another group. Once we add a group, clear it so
    // we don't add it again for every member of a wide union.
    for current in declarations.values() do
      for group in groups.values() do
        for member in group.values() do
          if _is_copy(current, member) then
            _add_declarations(group)
            group.clear()
            break
          end
        end
      end
    end

  fun ref _add_declarations(group: Array[AST]) =>
    for member in group.values() do
      if not is_declaration(member) then declarations.push(member) end
    end

  fun tag _methods_named(name: String, entity: AST): Array[AST] =>
    """
    Return the methods with the name `name` that are written in `entity` or in a
    type that it provides, and those that the compiler added to one of them.
    """
    let result = Array[AST]
    for provider in _providers(entity).values() do
      for member in Members(provider).values() do
        match member.id()
        | TokenIds.tk_fun() | TokenIds.tk_be() | TokenIds.tk_new() =>
          if (not member.is_inherited_code()) and (_name(member) == name) then
            result.push(member)
          end
        end
      end
    end
    result

  fun _is_method(): Bool =>
    try
      match declarations(0)?.id()
      | TokenIds.tk_fun() | TokenIds.tk_be() | TokenIds.tk_new() => true
      else
        false
      end
    else
      false
    end

  fun is_declared(): Bool =>
    """
    Return whether the target is a declaration. It isn't for something without
    a definition, such as the name of a package before a type.
    """
    try
      let id = declarations(0)?.id()
      match id
      | TokenIds.tk_fun() | TokenIds.tk_be() | TokenIds.tk_new()
      | TokenIds.tk_flet() | TokenIds.tk_fvar() | TokenIds.tk_embed()
      | TokenIds.tk_let() | TokenIds.tk_var() | TokenIds.tk_param()
      | TokenIds.tk_match_capture() | TokenIds.tk_typeparam()
      | TokenIds.tk_type() => true
      else
        TokenIds.is_entity(id)
      end
    else
      false
    end

  fun matches(ast: AST box): Bool =>
    """
    Return whether `ast` is a declaration of the target or refers to one.
    """
    // The group of the versions of a specialized method has no name.
    if ast.id() == TokenIds.tk_methodgroup() then return false end
    if is_declaration(ast) then return true end
    for definition in Members.definitions(ast).values() do
      if is_declaration(definition) then return true end
    end
    false

  fun is_declaration(ast: AST box): Bool =>
    """
    Return whether `ast` is a declaration of the target or a copy of one.
    """
    for declaration in declarations.values() do
      if _is_copy(ast, declaration) then return true end
    end
    false

class ref _SharedCallCollector is ASTVisitor
  """
  Collects the methods named `name` that one reference can stand for, for each
  reference with more than one.
  """
  let _target: _ReferenceTarget
  let _name: String
  let _groups: Array[Array[AST]]

  new ref create(
    target: _ReferenceTarget,
    name: String,
    groups: Array[Array[AST]])
  =>
    _target = target
    _name = name
    _groups = groups

  fun ref visit(ast: AST box): VisitResult =>
    if
      _ResolveASTTarget._is_reference(ast.id()) and
      (_target._name(ast) == _name)
    then
      let definitions = Members.definitions(ast)
      if definitions.size() > 1 then
        let group = Array[AST]
        for definition in definitions.values() do
          group.push(_target._written(definition))
        end
        _groups.push(group)
      end
    end
    Continue

class ref _VersionJoiner is ASTVisitor
  """
  If a type has a declaration of a target in a group of versions, adds the other
  versions in the group to the target.
  """
  let _target: _ReferenceTarget

  new ref create(target: _ReferenceTarget) =>
    _target = target

  fun ref visit(ast: AST box): VisitResult =>
    // A visit skips a group that has its position in another file, so get the
    // groups from the type.
    if not TokenIds.is_entity(ast.id()) then return Continue end
    try
      for member in ast(4)?.children() do
        if member.id() == TokenIds.tk_methodgroup() then _join(member) end
      end
    end
    Continue

  fun ref _join(group: AST) =>
    let versions = Members.versions(group)
    for version in versions.values() do
      if _target.is_declaration(version) then
        for other in versions.values() do
          if not _target.is_declaration(other) then
            _target.declarations.push(_target._written(other))
          end
        end
        break
      end
    end

class ref _BindingGroups is ASTVisitor
  let groups: Array[Array[AST]] = Array[Array[AST]]
  let _name: String
  let _rename: Bool
  let _reads: Array[AST]
  let fixed: Array[AST] = Array[AST]

  new create(name: String, rename: Bool, reads: Array[AST]) =>
    _name = name
    _rename = rename
    _reads = reads

  fun ref visit(ast: AST box): VisitResult =>
    // Matches NAMED_CAPTURE_ANNOTATION in src/libponyc/expr/lambda.h.
    // If the strings differ, rename misses uses of the captured name in
    // the literal.
    if
      (ast.id() == TokenIds.tk_seq()) and
      ast.has_annotation("ponyint_named_capture")
    then
      try
        let source = ast(0)?
        let id = ASTIdentifier.identifier_node(source)
        if (id.id() == TokenIds.tk_id()) and (id.nice_name() == _name) then
          let field = _capture_field(ast)?
          _reads.push(field)
          groups.push([field; source.definitions()(0)?])
        end
      end
    elseif _rename and (ast.id() == TokenIds.tk_call()) then
      let required = if _name == "value" then fixed end
      for arg in _NamedArguments(ast where fixed = required).values() do
        if arg.parameters.size() > 1 then
          try
            if arg.parameter(0)?.nice_name() == _name then
              groups.push(arg.parameters)
            end
          end
        end
      end
    elseif _rename and TokenIds.is_entity(ast.id()) then
      try
        for member in ast(4)?.children() do
          if member.id() == TokenIds.tk_methodgroup() then
            _join_parameters(member)
          end
        end
      end
    end
    Continue

  fun _capture_field(init: AST box): AST ? =>
    match FieldInitializer.field_of(init)
    | let field: AST => return field
    end
    // An implicit capture goes straight to the constructor. The field and
    // the argument both have the position of the first use.
    let args = init.parent() as AST
    if args.id() != TokenIds.tk_positionalargs() then error end
    let literal = Literals.type_of((args.parent() as AST)(0)?) as AST
    for field in Members(literal).values() do
      if
        FieldInitializer.is_field(field) and
        (field.position() == init.position()) and
        (field(0)?.nice_name() == _name)
      then
        return field
      end
    end
    error

  fun ref _join_parameters(member: AST) =>
    // A specialization must use the same parameter names as the default,
    // even when no call in the workspace uses a named argument.
    let params = Array[AST]
    for method in Members.versions(member).values() do
      try
        for param in method(3)?.children() do
          if param(0)?.nice_name() == _name then params.push(param) end
        end
      end
    end
    if params.size() > 1 then groups.push(params) end
