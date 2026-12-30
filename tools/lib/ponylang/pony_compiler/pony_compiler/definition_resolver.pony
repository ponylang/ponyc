// use "debug"
use "assert"
use "collections"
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

  fun _enclosing_entity(ast: AST box): (AST | None) =>
    """
    The class, trait or other entity that `ast` is in.
    """
    // this is a cheap brute force-trick, just
    // iterating upwards the AST
    var parent = ast.parent()
    while true do
      match \exhaustive\ parent
      | let p: AST if TokenIds.is_entity(p.id()) => return p
      | let p: AST => parent = p.parent()
      | None => return None
      end
    end
    None

  fun _find_in_type(ttype: AST, name: String, site: AST box): Array[AST] =>
    """
    The definitions of the member `name` that a value of type `ttype` can have.
    `site` is where the value is used.
    """
    let search = _MemberSearch(name, site)
    search.find_in(ttype)
    search.found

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
        // the definition is set in function
        // refer_this_dot in libponyc, but not
        // for a chain on `this`
        let own =
          if receiver.id() == TokenIds.tk_this() then
            _data_ast(ast)
          else
            Array[AST]
          end
        if own.size() > 0 then
          own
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
            receiver_type, method_name, ast)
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
          _find_in_type(lhs_type, rhs_id, ast)
        else
          // Debug("Error resolving field definiton")
          []
        end
      end
    | TokenIds.tk_this() =>
      match _enclosing_entity(ast)
      | let entity: AST => [entity]
      else
        []
      end
    | TokenIds.tk_typeref() =>
      // typerefs have their definition set in their
      // data field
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
          {(mod: AST): AST ? => mod.child() as AST })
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
    | TokenIds.tk_uniontype() =>
      // `(C ref | C box)` has the definition of `C`. A union of types with
      // different definitions has none.
      let found = Array[AST]
      for member in ast.children() do
        let defs = resolve(member)
        if defs.size() == 0 then
          return []
        end
        for def in defs.values() do
          if not found.contains(def, {(a, b) => a == b }) then
            found.push(def)
          end
        end
      end
      if found.size() == 1 then found else [] end
    else
      // Debug(
      // "Dunno how to resolve definition for "
      // + ast.debug())
      []
    end

class _MemberSearch
  """
  Looks for a member in every part of a type that can have it.
  """
  let _name: String
  let _site: AST box
  embed found: Array[AST] = Array[AST]

  new create(name: String, site: AST box) =>
    _name = name
    _site = site

  fun ref find_in(
    ttype: AST,
    depth: USize = 0,
    alias_use: (_AliasUse | None) = None)
  =>
    """
    Look in `ttype`. `alias_use` is the use of the type alias that `ttype` is
    written in, if there is one.
    """
    // An alias or a type parameter that leads back to itself has no end.
    if depth > 100 then return end

    match ttype.id()
    | TokenIds.tk_nominal() => _find_in_definition(ttype)
    | TokenIds.tk_thistype() =>
      match DefinitionResolver._enclosing_entity(_site)
      | let entity: AST => _add(entity)
      end
    | TokenIds.tk_uniontype() | TokenIds.tk_isecttype() =>
      // In an intersection, not every member needs to have it.
      for member in ttype.children() do
        find_in(member, depth + 1, alias_use)
      end
    | TokenIds.tk_arrow() =>
      try find_in(ttype(1)?, depth + 1, alias_use) end
    | TokenIds.tk_typealiasref() =>
      try
        let alias = DefinitionResolver._data_ast(ttype)(0)?
        find_in(
          alias(3)?(0)?,
          depth + 1,
          _AliasUse(alias(1)?, ttype(1)?, alias_use))
      end
    | TokenIds.tk_typeparamref() =>
      try
        let param = DefinitionResolver._data_ast(ttype)(0)?
        try
          let use' = alias_use as _AliasUse
          find_in(use'.argument_for(param)?, depth + 1, use'.outer)
        else
          find_in(param(1)?, depth + 1, alias_use)
        end
      end
    end

  fun ref _find_in_definition(nominal: AST) =>
    try _add(DefinitionResolver._data_ast(nominal)(0)?) end

  fun ref _add(entity: AST) =>
    match entity.find_in_scope(_name)
    | let member: AST =>
      if not found.contains(member, {(a, b) => a == b }) then
        found.push(member)
      end
    end

class _AliasUse
  """
  A use of a type alias.
  """
  let _params: AST
  let _arguments: AST
  // The use of the alias that the arguments are written in, if there is one.
  let outer: (_AliasUse | None)

  new create(params: AST, arguments: AST, outer': (_AliasUse | None)) =>
    _params = params
    _arguments = arguments
    outer = outer'

  fun argument_for(param: AST): AST ? =>
    """
    Return the argument for `param`. Raises an error if that isn't a type
    parameter of the alias.
    """
    var i: USize = 0
    while _params(i)? != param do i = i + 1 end
    _arguments(i)?
