use "pony_compiler"

primitive Members
  """
  Lists the members of a type.
  """
  fun apply(entity: AST box): Array[AST] =>
    """
    Return the fields and methods of `entity`. Each version of a specialized
    method is a member of its own. The versions are next to each other, even if
    another member is written between them.
    """
    let result = Array[AST]
    try
      let members = entity(4)?
      if members.id() == TokenIds.tk_members() then
        for member in members.children() do
          result.concat(versions(member).values())
        end
      end
    end
    result

  fun versions(method: AST): Array[AST] =>
    """
    Return the versions of a specialized method if `method` is a group of them,
    or only `method` if it isn't.
    """
    let result = Array[AST]
    if method.id() == TokenIds.tk_methodgroup() then
      for version in method.children() do result.push(version) end
    else
      result.push(method)
    end
    result

  fun definitions(node: AST box): Array[AST] =>
    """
    Return the definitions that `node` refers to. For a specialized method,
    those are all of its versions, because the type arguments determine which
    one a call runs.
    """
    let result = Array[AST]
    for definition in node.definitions().values() do
      result.concat(versions(definition).values())
    end
    result

  fun declared_type_param(type_param: AST box): (AST | None) =>
    """
    Return the type parameter that is written at the position of `type_param`,
    or None if there isn't one. The compiler has copies with that position, for
    example in an `iftype`, in a literal and in an inherited method. A part of a
    copy can be from another place.
    """
    try
      var program = type_param.parent() as AST
      while program.id() != TokenIds.tk_program() do
        program = program.parent() as AST
      end
      let file = type_param.source_file() as String val
      for package in program.children() do
        for source in package.children() do
          if
            (source.id() == TokenIds.tk_file()) and
            try (source.source_file() as String val) == file else false end
          then
            return _written_type_param(source, type_param.position())
          end
        end
      end
    end
    None

  fun _written_type_param(scope: AST, position: Position): (AST | None) =>
    """
    Return the type parameter at `position` of a type or a method in `scope`.
    The compiler adds the types of literals and lambda types at the end of the
    file, so the first one that isn't inherited is the one that is written.
    """
    for child in scope.children() do
      if child.is_inherited_code() then continue end
      match child.id()
      | TokenIds.tk_typeparams() =>
        for type_param in child.children() do
          if type_param.position() == position then return type_param end
        end
      | TokenIds.tk_members() | TokenIds.tk_methodgroup()
      | TokenIds.tk_class() | TokenIds.tk_actor() | TokenIds.tk_struct()
      | TokenIds.tk_primitive() | TokenIds.tk_trait() | TokenIds.tk_interface()
      | TokenIds.tk_type() | TokenIds.tk_fun() | TokenIds.tk_be()
      | TokenIds.tk_new() =>
        match _written_type_param(child, position)
        | let found: AST => return found
        end
      end
    end
    None

  fun entity_of(member: AST box): (AST | None) =>
    """
    Return the type that has `member`, or None if it isn't a member of one.
    """
    try
      var members = member.parent() as AST
      if members.id() == TokenIds.tk_methodgroup() then
        members = members.parent() as AST
      end
      if members.id() == TokenIds.tk_members() then
        return members.parent() as AST
      end
    end
    None
