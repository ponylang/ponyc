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
