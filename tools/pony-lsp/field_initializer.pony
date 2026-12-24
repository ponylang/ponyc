use "pony_compiler"

primitive FieldInitializer
  """
  Finds initializers where they are written. The compiler moves the initializer
  of a field out of the field, and puts a copy of `field = initializer` at the
  start of each constructor of the type. The copy has the position of the field.

  The fields of an object literal that isn't an actor have no such copy, and
  neither do the captures of a lambda, which are fields too. Their initializers
  stay in the method that has the literal. `in_literal` finds the initializer of
  such a field, and `field_of` finds the field of such an initializer.
  """
  // Matches `sugar_entity` in `src/libponyc/pass/sugar.c`. If the two differ,
  // the ranges of fields end before their initializers.
  fun of(field: AST box): (AST | None) =>
    """
    Return a copy of the initializer of `field`, or None if no constructor has
    one.
    """
    if not is_field(field) then return None end
    try
      for member in (field.parent() as AST).children() do
        if is_field(member) then continue end
        let method = Members.versions(member)(0)?
        if
          (method.id() == TokenIds.tk_new()) and
          (not method.is_inherited_code())
        then
          // Each constructor has a copy of every initializer.
          return _in_constructor(method, field.position())
        end
      end
    end
    None

  fun field_of(initializer: AST box): (AST | None) =>
    """
    Return the field that `initializer` belongs to, or None if it isn't the
    initializer of one. `initializer` is the node where the compiler has put it:
    a copy in a constructor, or the original in the method that has the literal.
    """
    try
      let assign = initializer.parent() as AST
      match _literal_field(assign)
      | let field: AST => return field
      end
      if not initializer.is_type_field_init() then return None end
      let constructor = (assign.parent() as AST).parent() as AST
      for member in Members(Members.entity_of(constructor) as AST).values() do
        if is_field(member) and (member.position() == assign.position()) then
          return member
        end
      end
    end
    None

  fun in_literal(field: AST box): (AST | None) =>
    """
    Return the initializer of `field` if it is a field of an object literal that
    isn't an actor, or a capture of a lambda. Return None if it is another field
    or has no initializer. This looks through the whole file.
    """
    if not is_field(field) then return None end
    try
      let literal = Members.entity_of(field) as AST
      if
        (literal.id() == TokenIds.tk_actor()) or
        (not DocumentSymbols.is_synthetic_entity(literal))
      then
        return None
      end
      var block = Literals.use_of(literal) as AST
      while true do
        var last: (AST | None) = None
        for child in block.children() do
          match _literal_field(child)
          // A literal in the field of a type with two constructors has two
          // copies, and `field` can be in either.
          | let found: AST if found.position() == field.position() =>
            return child(1)?
          end
          last = child
        end
        block = last as AST
        if not Literals.is_part(block) then return None end
      end
    end
    None

  fun _literal_field(assign: AST box): (AST | None) =>
    """
    Return the field if `assign` puts its initializer into the variable that the
    compiler made for that, or None.
    """
    // Matches `lower_literal_fields` in `src/libponyc/expr/lambda.c` and
    // `LITERAL_FIELD_BINDING_ANNOTATION` in `src/libponyc/expr/lambda.h`. The
    // block after `assign` starts with a local variable for the field. If they
    // differ, the selection leaves out the field, and the field ends before its
    // initializer.
    try
      if
        (assign.id() == TokenIds.tk_assign()) and
        assign(0)?.has_annotation("ponyint_literal_field_binding")
      then
        return (assign.sibling() as AST)(0)?(0)?.literal_field_def()
      end
    end
    None

  fun is_field(ast: AST box): Bool =>
    match ast.id()
    | TokenIds.tk_flet() | TokenIds.tk_fvar() | TokenIds.tk_embed() => true
    else
      false
    end

  fun is_copied_assignment(ast: AST box): Bool =>
    """
    Return whether `ast` is an assignment that the compiler put into a
    constructor for the initializer of a field.
    """
    _initializer(ast) isnt None

  fun visit(node: AST box, visitor: ASTVisitor ref) =>
    """
    Visit everything below `node`, as `AST.visit` does, but visit an initializer
    in its field and not in the constructors.
    """
    let in_fields: _InitializersInFields ref = _InitializersInFields(visitor)
    if node.visit(in_fields) is Continue then
      in_fields.visit_initializer(node)
    end

  fun _in_constructor(constructor: AST, field: Position): (AST | None) =>
    try
      // In the constructor of an object literal, the assignments of captured
      // variables come before the copies.
      let generated =
        DocumentSymbols.is_synthetic_entity(
          Members.entity_of(constructor) as AST)
      for statement in constructor(7)?.children() do
        match _initializer(statement)
        | let initializer: AST =>
          if statement.position() == field then return initializer end
        else
          // The copies come before the code of any other constructor.
          if not generated then return None end
        end
      end
    end
    None

  fun _initializer(assign: AST box): (AST | None) =>
    if assign.id() == TokenIds.tk_assign() then
      for child in assign.children() do
        if child.is_type_field_init() then return child end
      end
    end
    None

class ref _InitializersInFields is ASTVisitor
  """
  Passes the nodes of a visit on to another visitor, without the copies of
  initializers in constructors. Passes on the initializer of a field as the last
  thing in the field.
  """
  let _visitor: ASTVisitor ref
  // How many skipped nodes the visit is inside of.
  var _depth: USize = 0

  new ref create(visitor: ASTVisitor ref) =>
    _visitor = visitor

  fun ref visit(ast: AST box): VisitResult =>
    if (_depth > 0) or FieldInitializer.is_copied_assignment(ast) then
      _depth = _depth + 1
      Continue
    else
      _visitor.visit(ast)
    end

  fun ref leave(ast: AST box): VisitResult =>
    if _depth > 0 then
      _depth = _depth - 1
      return Continue
    end
    if visit_initializer(ast) is Stop then return Stop end
    _visitor.leave(ast)

  fun ref visit_initializer(field: AST box): VisitResult =>
    """
    Visit the initializer of `field`, if it is a field that has one.
    """
    match FieldInitializer.of(field)
    | let initializer: AST =>
      if _visitor.visit(initializer) is Stop then return Stop end
      if initializer.visit(this) is Stop then return Stop end
      _visitor.leave(initializer)
    else
      Continue
    end
