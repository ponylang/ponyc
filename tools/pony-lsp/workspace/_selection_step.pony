use ".."
use "pony_compiler"

primitive _SelectionStep
  """
  Decides which nodes around the cursor have a step when the selection grows.
  The compiler adds nodes for operators, array literals and other expressions,
  and most of those have a range that ends in the middle of the expression.
  """
  fun apply(ast: AST box): (AST box | None) =>
    """
    Return the node that has the range of the step for `ast`. Return None if
    there is no step, because the range has only a part of an expression or has
    code that isn't a part of `ast`.
    """
    match ast.id()
    // The versions of a specialized method don't have to be next to each other.
    | TokenIds.tk_methodgroup() => return None
    // This has the condition and the code after `then`.
    | TokenIds.tk_iftype() => return None
    // The members of a literal can end before the last initializer does.
    | TokenIds.tk_members() =>
      match ast.parent()
      | let entity: AST if DocumentSymbols.is_synthetic_entity(entity) =>
        return None
      end
    | TokenIds.tk_string() =>
      // The compiler makes one string of `"a" + "b"`, at the operator.
      if not SourceText.has_character(ast, '"') then return None end
    | TokenIds.tk_typeargs() =>
      // The type of `[as T: x]` is an `Array[T]` at the `[`.
      try
        let name = (ast.parent() as AST)(1)?
        if
          (name.id() == TokenIds.tk_id()) and
          SourceText.has_character(name, '[')
        then
          return None
        end
      end
    | TokenIds.tk_id() | TokenIds.tk_typeref() =>
      if not _has_written_name(ast) then return None end
    | TokenIds.tk_funref() | TokenIds.tk_beref()
    | TokenIds.tk_funchain() | TokenIds.tk_bechain()
    | TokenIds.tk_newref() | TokenIds.tk_newberef()
    =>
      // Without the name, or type arguments after it, it is only what is in
      // front of that.
      if not _has_written_name(ast) then return try apply(ast(0)?) end end
    | TokenIds.tk_call() =>
      if _is_added_create(ast) then return try apply(ast(0)?) end end
      if _starts_with_joined_string(ast) then return None end
      if _fills_array(ast) then return None end
    | TokenIds.tk_assign() =>
      if _is_added_variable(ast) then return None end
      // `x in xs` in a `for` is an assignment to `x`.
      try
        if SelectionRanges.is_part_of_loop(ast(1)?) then return None end
      end
    // `x as T` is a `match` at the `as`, with a block for `x` and a case.
    | TokenIds.tk_cases() | TokenIds.tk_case() =>
      if SourceText.has_name(ast, "as") then return None end
    // The name in it is the `_`.
    | TokenIds.tk_dontcare() => return None
    | TokenIds.tk_positionalargs() =>
      if _are_added_arguments(ast) then return None end
    | TokenIds.tk_tuple() | TokenIds.tk_match_capture() =>
      if _is_in_as(ast) then return None end
    | TokenIds.tk_seq() =>
      if
        SourceText.has_name(ast, "as") or _is_in_as(ast) or
        _is_body_of_for(ast)
      then
        return None
      end
      match ast.parent()
      | let args: AST
        if (args.id() == TokenIds.tk_positionalargs()) and
          _are_added_arguments(args)
      =>
        return None
      end
    end
    if Literals.is_part(ast) then None else ast end

  fun _has_written_name(ast: AST box): Bool =>
    """
    Return whether the name in `ast` is in the source. `ast` is a name, or a
    reference to a method or a type. The name isn't there for an operator, for
    `x(y)` or `x(y) = z`, for a `create` that is left out, or for a type that
    the compiler made. If `ast` has type arguments, this is about those.
    """
    try
      let name = if ast.id() == TokenIds.tk_id() then ast else ast(1)? end
      if name.id() == TokenIds.tk_typeargs() then
        return SourceText.has_character(name, '[')
      end
      // The compiler puts an `@` in front of the name of a C function.
      match name.parent()
      | let parent: AST
        if (parent.id() == TokenIds.tk_fficall()) or
          (parent.id() == TokenIds.tk_ffidecl())
      =>
        return true
      end
      SourceText.has_name(name, name.token_value() as String)
    else
      true
    end

  fun _is_added_create(call: AST box): Bool =>
    """
    Return whether the compiler added `call`, as in `Foo.bar()`, where it calls
    `create` on `Foo`. The `create` for an array literal starts at its `[`.
    """
    try
      let method = call(0)?
      ((method.id() == TokenIds.tk_newref()) or
        (method.id() == TokenIds.tk_newberef())) and
        (Literals.type_of(method) is None) and
        (not SourceText.has_character(call, '(')) and
        (not SourceText.has_character(call, '['))
    else
      false
    end

  fun _is_added_variable(assign: AST box): Bool =>
    """
    Return whether `assign` gives a value to the variable that the compiler adds
    for an array literal, at the `[`, or for the iterator of a loop, at the
    `for`.
    """
    try
      let variable = assign(0)?
      ((variable.id() == TokenIds.tk_let()) or
        (variable.id() == TokenIds.tk_var())) and
        (not _has_written_name(variable(0)?)) and
        (SourceText.has_character(variable, '[') or
          SourceText.has_name(variable, "for"))
    else
      false
    end

  fun _fills_array(call: AST box): Bool =>
    """
    Return whether `call` is the `create` or a `push` that the compiler adds for
    an array literal with elements. They start at the `[`, and a written call at
    its `(`.
    """
    try
      SourceText.has_character(call, '[') and
        ((call(0)?.id() == TokenIds.tk_funref()) or
          _is_added_variable(call.parent() as AST))
    else
      false
    end

  fun _is_update_value(ast: AST box): Bool =>
    """
    Return whether `ast` is the `z` in `x(y) = z`. The compiler makes that a
    call with `z` as an argument, in a block at the `=`.
    """
    SourceText.has_character(ast, '=')

  fun _are_added_arguments(args: AST box): Bool =>
    """
    Return whether `args` aren't the arguments between a written `(` and `)`:

    - those of a call that fills an array literal
    - those of the constructor of a lambda, a partial application or an object
      literal
    - those of `x(y) = z`, which have the `z` too
    """
    try
      let call = args.parent() as AST
      if _fills_array(call) or (Literals.type_of(call(0)?) isnt None) then
        return true
      end
      for argument in args.children() do
        if _is_update_value(argument) then return true end
      end
    end
    false

  fun _starts_with_joined_string(call: AST box): Bool =>
    """
    Return whether `call` is an operator with `"a" + "b"` on its left side. The
    range starts at the `+` then.
    """
    var first = call
    try
      while first.id() != TokenIds.tk_string() do first = first(0)? end
      not SourceText.has_character(first, '"')
    else
      false
    end

  fun _is_in_as(ast: AST box): Bool =>
    """
    Return whether `ast` is a part of the pattern that the compiler makes for
    the type in `x as (A, B)`.
    """
    try
      var parent = ast.parent() as AST
      while
        (parent.id() == TokenIds.tk_seq()) or
        (parent.id() == TokenIds.tk_tuple()) or
        (parent.id() == TokenIds.tk_match_capture())
      do
        parent = parent.parent() as AST
      end
      (parent.id() == TokenIds.tk_case()) and SourceText.has_name(parent, "as")
    else
      false
    end

  fun _is_body_of_for(ast: AST box): Bool =>
    """
    Return whether `ast` is the body of the `while` that the compiler makes for
    a `for`. It starts at the `for`.
    """
    try
      ((ast.parent() as AST).id() == TokenIds.tk_while()) and
        SourceText.has_name(ast, "for")
    else
      false
    end
