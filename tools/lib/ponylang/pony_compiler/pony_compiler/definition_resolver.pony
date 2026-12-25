// use "debug"
use "assert"
use "itertools"
use @is_bare_cap_set[Bool](type_node: Pointer[_AST] box)


primitive DefinitionResolver
  """
  Given some `AST` named `ast`, calling
  `DefinitionResolver.resolve(ast)` will try to resolve an
  `Array[AST]` containing the AST-nodes of the definitions
  of `ast`.

  E.g. if `ast` is a reference to a class field
  (`TK_LETREF`), we try to resolve the field definition AST.
  """

  fun _data_ast(ast: AST box): Array[AST] =>
    """
    Interpret the data field of the provided `ast` as pointer
    to another `AST` and return it as an array.

    Returns an empty array if the data pointer of `ast` is
    `NULL`.
    """
    let ptr = @ast_data[Pointer[_AST] val](ast.raw)
    if ptr.is_null() then
      [as AST:]
    else
      [AST(ptr, ast.strtab)]
    end

  fun _find_in_type(
    ttype: AST,
    name: String box,
    result: Array[AST])
    : Array[AST] ?
  =>
    match ttype.id()
    | TokenIds.tk_nominal() =>
        let receiver_def = _data_ast(ttype)(0)?
        // Debug("searching inside definition: "
        // + receiver_def.debug())
        let found =
          receiver_def.find_in_scope(name) as AST
        // Debug("FOUND: " + found.debug())
        result.push(found)
        result
    | TokenIds.tk_thistype() =>
        // TODO
        result
    | TokenIds.tk_uniontype()
    | TokenIds.tk_isecttype() =>
      // recurse into type members
      var iter_result = result
      for type_member in ttype.children() do
        iter_result =
          _find_in_type(
            type_member, name, iter_result)?
      end
      iter_result
    else
      result
    end

  fun resolve(ast: AST box): Array[AST] =>
    """
    Try to resolve the definitions.
    """
    match ast.id()
    // locals (and synthetic bindings for lowered literal fields/captures)
    | TokenIds.tk_varref()
    | TokenIds.tk_letref() =>
      let defs = _data_ast(ast)
      try
        match defs(0)?.literal_field_def()
        | let field: AST => return [field]
        end
      end
      defs
    // parameters
    | TokenIds.tk_paramref() => _data_ast(ast)
    // functions, behaviours and constructors
    // these don't have a reference to the definition
    // in their data field - but we can look them up
    // via their types symbol table
    | TokenIds.tk_funref()
    | TokenIds.tk_beref()
    | TokenIds.tk_newref()
    | TokenIds.tk_newberef()
    | TokenIds.tk_funchain()
    | TokenIds.tk_bechain() =>
      try
        let receiver = ast.child() as AST
        // Debug("RECEIVER " + receiver.debug() )
        if receiver.id() == TokenIds.tk_this() then
          // the definition is set in function
          // refer_this_dot in libponyc
          _data_ast(ast)
        else
          let method = receiver.sibling() as AST
          // Debug("METHOD " + method.debug() )
          let method_name =
            method.token_value() as String
          let receiver_type =
            receiver.ast_type() as AST
          // Debug("RECEIVER TYPE "
          // + receiver_type.debug())
          _find_in_type(
            receiver_type, method_name, [])?
        end
      else
        []
      end
    // fields
    | TokenIds.tk_fvarref()
    | TokenIds.tk_fletref()
    | TokenIds.tk_embedref() =>
      let data = _data_ast(ast)
      if data.size() > 0 then
        data
      else
        // no AST in data, we gotta do an expensive
        // lookup. a type stores a pointer to its
        // definition in its data field
        try
          let lhs = ast.child() as AST
          let lhs_type = lhs.ast_type() as AST
          let rhs = lhs.sibling() as AST
          Assert(
            rhs.id() == TokenIds.tk_id(),
            "RHS not an ID, but " +
              rhs.id().string())?
          let rhs_id =
            rhs.token_value() as String
          _find_in_type(lhs_type, rhs_id, [])?
        else
          // Debug("Error resolving field definiton")
          []
        end
      end
    | TokenIds.tk_this() =>
      try
        // this is a cheap brute force-trick, just
        // iterating upwards the AST to see what the
        // entity (class etc.) is that we are in.
        var this_parent = ast.parent() as AST
        // Debug("THIS PARENT: "
        // + this_parent.debug())
        while
          not TokenIds.is_entity(this_parent.id())
        do
          this_parent =
            this_parent.parent() as AST
          // Debug("THIS PARENT: "
          // + this_parent.debug())
        end
        [this_parent]
      else
        []
      end
    | TokenIds.tk_typeref() =>
      // typerefs have their definition set in their
      // data field
      _data_ast(ast)
    | TokenIds.tk_typealiasref() =>
      // type alias refs have their definition set in
      // their data field
      _data_ast(ast)
    | TokenIds.tk_typeparamref() =>
      // type param refs have their definition set in
      // their data field
      _data_ast(ast)
    | TokenIds.tk_tupleelemref() =>
      // go to the tuple lhs definition
      try
        let lhs = ast.child() as AST
        // TODO: if the definition has an explicit type
        // definition we can further refine the result
        // to point to the tuple elem type definition
        resolve(lhs)
      else
        // Debug(
        // "Error resolving tuple element ref")
        []
      end
    | TokenIds.tk_moduleref() =>
      // return the first file in each module - as
      // an editor will never be able to open a module
      let module_defs = _data_ast(ast)
      let num_modules = module_defs.size()
      Iter[AST](module_defs.values())
        .filter_map[AST](
          {(mod: AST) => mod.child() })
        .collect(Array[AST](num_modules))
    | TokenIds.tk_nominal() if @is_bare_cap_set(ast.raw) =>
      // a capability set without a type, such as the `#send` in `[A: #send]`.
      // Its definition is one that the compiler uses for itself.
      []
    | TokenIds.tk_nominal()
    | TokenIds.tk_typealiasref() =>
      // the definition of the type is set as ast-data
      // in the names pass
      _data_ast(ast)
    else
      // Debug(
      // "Dunno how to resolve definition for "
      // + ast.debug())
      []
    end
