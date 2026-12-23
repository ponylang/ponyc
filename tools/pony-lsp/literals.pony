use "pony_compiler"

primitive Literals
  """
  Finds the types that the compiler makes for lambdas, lambda types, partial
  applications and object literals. The compiler moves the code of a literal to
  the type that it makes.
  """
  fun type_of(ast: AST box): (AST | None) =>
    """
    Return the type that the compiler made for a literal if `ast` refers to its
    constructor, or None. The call of the constructor is what is left of the
    literal in the method that it is written in.
    """
    try
      // An object literal with a behavior is an actor.
      if
        (ast.id() != TokenIds.tk_newref()) and
        (ast.id() != TokenIds.tk_newberef())
      then
        return None
      end
      // definitions() is slow, so look at the name of the type first.
      var generated = false
      for child in ast(0)?.children() do
        if child.id() == TokenIds.tk_id() then
          generated = (child.token_value() as String).at("$")
        end
      end
      if generated then
        return Members.entity_of(ast.definitions()(0)?)
      end
    end
    None

  fun use_of(literal: AST box): (AST | None) =>
    """
    Return what is left of a literal where it is written, or None if there is
    nothing: the call of the constructor of the type `literal`, or the reference
    to it for a lambda type.
    """
    var file: AST box = literal
    try
      while file.id() != TokenIds.tk_file() do file = file.parent() as AST end
    else
      return None
    end
    let finder =
      object ref is ASTVisitor
        var found: (AST | None) = None

        fun ref visit(ast: AST box): VisitResult =>
          match Literals.type_of(ast)
          | let entity: AST if entity.position() == literal.position() =>
            found = ast.parent()
            return Stop
          end
          if Literals._is_lambda_type_reference(ast, literal) then
            found = AST(ast.raw, ast.strtab)
            return Stop
          end
          Continue
      end
    file.visit(finder)
    finder.found

  fun _is_lambda_type_reference(ast: AST box, entity: AST box): Bool =>
    try
      (ast.id() == TokenIds.tk_nominal()) and
        (ast.position() == entity.position()) and
        ((ast(1)?.token_value() as String) ==
          (entity(0)?.token_value() as String))
    else
      false
    end

  fun is_partial_application(entity: AST box): Bool =>
    """
    Return whether the compiler made the type `entity` from a partial
    application.
    """
    // Matches `PARTIAL_APP_ANNOTATION` in `src/libponyc/expr/lambda.h`. If the
    // string differs, the applied method counts as a part of the method that
    // applies it.
    entity.has_annotation("ponyint_partial_app")

  fun is_location(entity: AST box): Bool =>
    """
    Return whether the compiler made the type `entity` from a `__loc`.
    """
    // Matches `LOCATION_ANNOTATION` in `src/libponyc/pass/sugar.h`. If the
    // string differs, signature help shows a `__loc` that the compiler filled
    // in as a written argument.
    entity.has_annotation("ponyint_location")

  fun is_written_constructor(method: AST box): Bool =>
    """
    Return whether `method` is a constructor of an object literal that is
    written there. The compiler adds one too.
    """
    // Matches `create_name` in `expr_object` in `src/libponyc/expr/lambda.c`.
    // An object literal can't have a written `create`.
    try
      let name = method(1)?.token_value() as String
      (method.id() == TokenIds.tk_new()) and
        (name != "create") and (name != "$create")
    else
      false
    end

  fun is_lambda(entity: AST box): Bool =>
    """
    Return whether the compiler made the type `entity` from a lambda or a
    partial application.
    """
    // Matches `LAMBDA_OBJECT_ANNOTATION` in `src/libponyc/expr/lambda.h`. If
    // the string differs, the call hierarchy shows a lambda as a caller of its
    // own, a range can include a type that isn't written, and a capture list
    // has no inlay hints.
    entity.has_annotation("ponyint_lambda_object")

  fun is_implicit_capture(field: AST box): Bool =>
    """
    Return whether the compiler added `field` to the type that it made for a
    literal, because the literal uses a variable from outside of it. The field
    is at the first use of the variable. This is false for a variable in the
    capture list of a lambda.
    """
    // Matches the positions of the fields that `capture_by_name` and
    // `make_capture_field` build in `src/libponyc/expr/lambda.c`. If they
    // differ, there are inlay hints where a captured variable is used, or none
    // in a capture list.
    try
      // A written field is at its `let`, `var` or `embed`.
      if field.position() != field(0)?.position() then return false end
      let entity = Members.entity_of(field) as AST
      if not is_lambda(entity) then return true end
      let finder =
        object ref is ASTVisitor
          fun ref visit(ast: AST box): VisitResult =>
            if ast.position() == field.position() then Stop else Continue end
        end
      for part in code(entity).values() do
        if part.visit(finder) is Stop then return true end
      end
    end
    false

  fun code(literal: AST box): Array[AST] =>
    """
    Return the code that a range has to include to end where the literal ends:
    the body of a lambda, or the methods of an object literal. The result is
    empty for a partial application and for `__loc`, because their methods
    aren't in the source.
    """
    let result = Array[AST]
    if is_partial_application(literal) or is_location(literal) then
      return result
    end
    for member in Members(literal).values() do
      if member.is_inherited_code() then continue end
      if is_lambda(literal) then
        // A parameter can have a type that isn't written. The body comes after
        // the parameters, so they don't matter for the end.
        if member.id() == TokenIds.tk_fun() then
          try result.push(member(7)?) end
        end
      elseif
        (member.id() == TokenIds.tk_fun()) or
        (member.id() == TokenIds.tk_be()) or
        is_written_constructor(member)
      then
        result.push(member)
      end
    end
    result
