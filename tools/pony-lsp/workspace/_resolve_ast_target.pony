use ".."
use "collections"
use "pony_compiler"

primitive _ResolveASTTarget
  """
  Validates that `node` is referenceable and resolves it to its definition.

  Returns the definition, or `None` if:
  - the node is a literal (tk_true/false/int/float/string)
  - the node is a synthetic newref inside a same-position tk_call
    (desugared type-literal expressions such as `None`)
  - the node is a reference, and its definition can't be found
  """
  fun apply(node: AST box): (_ReferenceTarget | None) =>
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
    var count: USize = 0
    while count < declarations.size() do
      count = declarations.size()
      for group in groups.values() do _join(group) end
    end

  fun ref _join(group: Array[AST]) =>
    """
    Add all methods in `group` if one of them is a declaration already.
    """
    for method in group.values() do
      if is_declaration(method) then
        for other in group.values() do
          if not is_declaration(other) then declarations.push(other) end
        end
        return
      end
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
