use "pony_compiler"

use @ast_checkflag[I32](ast: Pointer[None] tag, flag: U32)

class ref SkipUnwrittenTypes is ASTVisitor
  """
  Passes the nodes of a visit on to another visitor, except for types and parts
  of types that aren't in the source. The compiler adds them with the position
  of the declaration that they come from, such as the return type of a called
  method.
  """
  let _columns: (Columns | None)
  let _visitor: ASTVisitor ref
  // How many skipped nodes the visit is inside of.
  var _depth: USize = 0

  new ref create(visitor: ASTVisitor ref, columns: (Columns | None) = None) =>
    _columns = columns
    _visitor = visitor

  fun ref visit(ast: AST box): VisitResult =>
    if (_depth > 0) or UnwrittenType(ast, _columns) then
      _depth = _depth + 1
      Continue
    else
      _visitor.visit(ast)
    end

  fun ref leave(ast: AST box): VisitResult =>
    if _depth > 0 then
      _depth = _depth - 1
      Continue
    else
      _visitor.leave(ast)
    end

primitive UnwrittenType
  """
  Tells types that the compiler added from those in the source.
  """
  fun apply(ast: AST box, columns: (Columns | None) = None): Bool =>
    """
    Return whether `ast` is one of these:

    - the inferred type of a local variable
    - the type of a captured variable or of a parameter of a lambda, if none is
      written there
    - the return type of a constructor or a behavior
    - inferred type arguments or copies on a compiler-generated type
    - a type argument that is the default of its type parameter
    - the package of a type name
    - the copies of type parameters in an `iftype` condition or guard
    """
    match ast.parent()
    | let parent: AST =>
      if ast.id() == TokenIds.tk_typeargs() then
        // The compiler sets the data of a list that it inferred.
        return (not ast.data[None]().is_null()) or
          _is_synthetic_reference(parent, ast)
      end
      match parent.id()
      | TokenIds.tk_iftype() | TokenIds.tk_iftypeguard() =>
        ast.id() == TokenIds.tk_typeparams()
      | TokenIds.tk_let() | TokenIds.tk_var() =>
        // Matches `AST_FLAG_INFERRED_TYPE` in `src/libponyc/ast/ast.h`. If the
        // value differs, ranges can end where another method is declared.
        (ast.sibling_idx() == 1) and
          (@ast_checkflag(parent.raw, 0x400000) != 0)
      | TokenIds.tk_fvar() | TokenIds.tk_param() =>
        (ast.sibling_idx() == 1) and _is_untyped(parent, columns)
      | TokenIds.tk_new() | TokenIds.tk_be() =>
        ast.sibling_idx() == 4
      | TokenIds.tk_nominal() =>
        // If a package is written, it is the last child.
        (ast.id() == TokenIds.tk_id()) and (ast.sibling_idx() == 0)
      | TokenIds.tk_typeargs() =>
        _is_default(ast, parent)
      else
        false
      end
    else
      false
    end

  fun _is_untyped(variable: AST box, cached: (Columns | None)): Bool =>
    """
    Return whether `variable` is a captured variable or a parameter of a lambda
    without a written type. Its type is a copy of one that is written somewhere
    else.
    """
    try
      if
        ((variable.id() == TokenIds.tk_param()) and
          (not _is_lambda_parameter(variable))) or
        ((variable.id() == TokenIds.tk_fvar()) and
          (not Literals.is_capture(variable)))
      then
        return false
      end
      let columns =
        match cached
        | let current: Columns
          if current.source.cpointer() ==
            (variable.source_contents() as String box).cpointer()
        =>
          current
        else
          Columns(variable)
        end
      let name_end =
        SourceScanner.skip_name(
          columns.source, columns.index(variable(0)?.position()))
      not SourceScanner.at(
        columns.source,
        SourceScanner.skip_space(columns.source, name_end)?,
        ':')
    else
      false
    end

  fun _is_lambda_parameter(variable: AST box): Bool =>
    try
      (variable.id() == TokenIds.tk_param()) and
        Literals.is_lambda(
          Members.entity_of(
            (variable.parent() as AST).parent() as AST) as AST)
    else
      false
    end

  fun _is_synthetic_reference(parent: AST box, args: AST box): Bool =>
    // The type of an object literal copies the surrounding type parameters.
    // An array literal also has the name and arguments at one position, but
    // its element type can be written.
    try
      ((parent.id() == TokenIds.tk_typeref()) or
        (parent.id() == TokenIds.tk_nominal())) and
        (parent.position() == args.position()) and
        (parent(1)?.position() == args.position()) and
        DocumentSymbols.is_synthetic_entity(parent.definitions()(0)?)
    else
      false
    end

  fun _is_default(ast: AST box, type_args: AST box): Bool =>
    """
    Return whether the type argument `ast` is a copy of the default of its type
    parameter. The copy has the position of the default.
    """
    try
      let type_ref = type_args.parent() as AST
      if type_ref.id() != TokenIds.tk_nominal() then
        // Matches `AST_FLAG_DEFAULT_TYPEARG` in `src/libponyc/ast/ast.h`. If
        // the value differs, the range of a call can end at the declaration of
        // the called method.
        if @ast_checkflag(ast.raw, 0x800000) != 0 then return true end
      end
      let default_type =
        type_ref.definitions()(0)?(1)?(ast.sibling_idx())?(2)?
      (default_type.id() != TokenIds.tk_none()) and
        (default_type.position() == ast.position()) and
        ((default_type.source_file() as String val) ==
          (ast.source_file() as String val))
    else
      false
    end
