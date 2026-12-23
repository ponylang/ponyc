use ".."
use "collections"
use "pony_compiler"
use "json"

use @ast_is_type_field_init[Bool](ast: Pointer[None] tag)

primitive CallHierarchy
  """
  Handles textDocument/prepareCallHierarchy, callHierarchy/incomingCalls,
  and callHierarchy/outgoingCalls.

  A call belongs to the method that it is written in. That includes the calls
  in a lambda, but not those in the methods of an object literal, which have
  entries of their own. A call in the initializer of a field belongs to the
  type. If that's an object literal, it belongs to the method that has the
  literal.
  """

  fun prepare(node: AST box, paths: ClientPaths box): (JSONArray | None) =>
    """
    Resolve the method at `node` and build a CallHierarchyItem array.
    Returns one item for a declaration or one item per definition for a
    polymorphic call site. Returns None if no method is found.
    """
    var found = false
    var arr = JSONArray
    for method in _methods_for_node(node).values() do
      match \exhaustive\ _build_item(method, paths)
      | let item: JSONObject =>
        arr = arr.push(item)
        found = true
      | None => None
      end
    end
    if found then
      arr
    else
      None
    end

  fun incoming_calls(
    node: AST box,
    modules: Map[String, ModuleState] box,
    paths: ClientPaths box): (JSONArray | None)
  =>
    """
    Resolve the method at `node`, then cross-module walk to collect all
    call sites, grouped by caller, which is a method or a type.
    """
    match \exhaustive\ _method_for_node(node)
    | let target: AST val =>
      let collector = _IncomingCallCollector(target, paths)
      _WorkspaceWalk(modules, collector)
      collector.result()
    | None => None
    end

  fun outgoing_calls(
    node: AST box,
    modules: Map[String, ModuleState] box,
    paths: ClientPaths box): (JSONArray | None)
  =>
    """
    Resolve the method at `node`, then walk its AST body to collect all
    methods it calls directly. For a type, collect those that the initializers
    of its fields call.
    """
    match \exhaustive\ _caller_for_node(node)
    | let caller: AST val =>
      let caller_file =
        try
          caller.source_file() as String val
        else
          ""
        end
      let collector =
        _OutgoingCallCollector(
          caller_file, paths where initializers = not _is_method(caller.id()))
      caller.visit(collector)
      collector.result()
    | None => None
    end

  fun _caller_for_node(node: AST box): (AST val | None) =>
    """
    Resolve `node` to the method or the type that is the caller at `node`.
    """
    match \exhaustive\ _method_for_node(node)
    | let method: AST val => method
    | None =>
      match TypeHierarchy._entity_for_node(node)
      | let entity: AST box => AST(entity.raw, entity.strtab)
      end
    end

  fun _is_field_initializer(ast: AST box): Bool =>
    """
    Return whether `ast` is the initializer of a field. The compiler moves it
    into each constructor of the type.
    """
    @ast_is_type_field_init(ast.raw)

  fun _literal_type(ast: AST box): (AST | None) =>
    """
    Return the type that the compiler made for a lambda, a partial application
    or an object literal if `ast` refers to its constructor, or None. The call
    of the constructor is what is left of the literal in the method that it is
    written in.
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
        return _entity_of(ast.definitions()(0)?)?
      end
    end
    None

  fun _is_lambda(entity: AST box): Bool =>
    """
    Return whether the compiler made the type `entity` from a lambda or a
    partial application.
    """
    // Matches `LAMBDA_OBJECT_ANNOTATION` in `src/libponyc/expr/lambda.h`. If
    // the string differs, a lambda is a caller of its own.
    entity.has_annotation("ponyint_lambda_object")

  fun _is_synthetic_newref(ast: AST box): Bool =>
    """
    Returns true when `ast` is a synthetic tk_newref desugared from a
    type-literal expression such as `None` — identified by having a tk_call
    parent at the same source position.
    """
    if ast.id() != TokenIds.tk_newref() then
      return false
    end
    try
      let par = ast.parent() as AST box
      (par.id() == TokenIds.tk_call()) and (par.position() == ast.position())
    else
      false
    end

  fun _methods_for_node(node: AST box): Array[AST val] =>
    """
    Resolve `node` to all candidate method AST nodes. Returns:
    - [method] when the cursor is on a method node (Module._refine_node
      already promotes a tk_id method-name to the enclosing method before
      the node reaches here).
    - All method definitions when the cursor is on a call reference (for
      polymorphic dispatch one item is emitted per concrete definition).
    - Empty array when no method is found.

    The returned methods may be in a different file from `node` (e.g. when
    the cursor is on a call-ref to a method defined in another module).
    """
    let result = Array[AST val]
    let nid = node.id()

    if _is_method(nid) then
      result.push(AST(node.raw, node.strtab))
      return result
    end

    for def in node.definitions().values() do
      if _is_method(def.id()) then
        result.push(def)
      end
    end

    result

  fun _method_for_node(node: AST box): (AST val | None) =>
    """
    Resolve `node` to the canonical method AST node. Returns the first
    match from `_methods_for_node`, or None if no method is found.
    See `_methods_for_node` for full resolution semantics.
    """
    try
      _methods_for_node(node)(0)?
    else
      None
    end

  fun _key(ast: AST box): String val =>
    """
    Return the identity of a method or a type, which is its file and position.
    The compiler can make more than one copy of it.
    """
    let file =
      try
        ast.source_file() as String val
      else
        ""
      end
    let pos = ast.position()
    recover val
      String
        .> append(file)
        .> push(':')
        .> append(pos.line().string())
        .> push(':')
        .> append(pos.column().string())
    end

  fun _is_method(id: TokenId): Bool =>
    (id == TokenIds.tk_fun()) or
    (id == TokenIds.tk_be()) or
    (id == TokenIds.tk_new())

  fun _is_call_ref(id: TokenId): Bool =>
    // Partial-application variants (tk_funapp, tk_beapp, tk_newapp) are
    // intentionally excluded: definitions() always returns empty for them.
    (id == TokenIds.tk_funref()) or
    (id == TokenIds.tk_funchain()) or
    (id == TokenIds.tk_beref()) or
    (id == TokenIds.tk_bechain()) or
    (id == TokenIds.tk_newref()) or
    (id == TokenIds.tk_newberef())

  fun _symbol_kind(id: TokenId): I64 =>
    if id == TokenIds.tk_new() then
      SymbolKinds.constructor()
    else
      SymbolKinds.method()
    end

  fun _entity_of(method: AST box): AST ? =>
    """
    Return the entity (class/actor/etc.) that has `method`. Errors if it isn't
    in one.
    """
    // The versions of a specialized method are in a group.
    var members = method.parent() as AST
    if members.id() == TokenIds.tk_methodgroup() then
      members = members.parent() as AST
    end
    members.parent() as AST

  fun _entity_name(method: AST box): String =>
    """
    Return the name of the entity (class/actor/etc.) enclosing `method`,
    or an empty string if the parent chain does not resolve to an entity.
    For an object literal, that's `object literal`, and for a lambda, it's the
    type of the lambda.
    """
    try
      _TypeFormatter._with_this(_entity_of(method)?(0)?.nice_name())
    else
      ""
    end

  fun _build_item(
    method: AST box,
    paths: ClientPaths box): (JSONObject | None)
  =>
    """
    Build a LSP CallHierarchyItem JSON object for the given method or entity AST
    node.
    """
    if TokenIds.is_entity(method.id()) then
      // An item of the type hierarchy has the same fields.
      return TypeHierarchy._build_item(method, paths)
    end
    try
      // Method child layout: [0]=annotation/cap [1]=name(tk_id) ...
      let id_node = method(1)?
      if id_node.id() != TokenIds.tk_id() then
        return None
      end
      let name = id_node.token_value() as String
      let detail = _entity_name(method)
      let kind = _symbol_kind(method.id())
      let file = method.source_file() as String val
      let uri = paths.to_uri(file)

      // child 1 is tk_id — its span covers only the declared name.
      (let sel_start, let sel_end) = id_node.span()
      let sel_range =
        LspPositionRange(
          LspPosition.from_ast_pos(sel_start),
          LspPosition.from_ast_pos_end(sel_end))

      // SiblingBound prevents the range from bleeding into the next member.
      // Fall back to sel_range when there is no next sibling.
      let full_range =
        match \exhaustive\ ASTClampedRange(method, file, SiblingBound(method))
        | let r: LspPositionRange => r
        | None => sel_range
        end

      var obj =
        JSONObject
          .update("name", name)
          .update("kind", kind)
          .update("uri", uri)
          .update("range", full_range.to_json())
          .update("selectionRange", sel_range.to_json())
      if detail.size() > 0 then
        obj = obj.update("detail", detail)
      end
      obj
    else
      None
    end

class ref _CallSites
  """
  The positions of the calls from one caller to one method, in the order of the
  source.
  """
  var _sites: Array[(Position, Position)] = Array[(Position, Position)]

  fun ref add(first: Position, last: Position) =>
    """
    Add the call from `first` to `last`, unless there is one at `first`. More
    than one definition of a method can be at the same position.
    """
    let sites = Array[(Position, Position)](_sites.size() + 1)
    var added = false
    for site in _sites.values() do
      if site._1 == first then return end
      if (not added) and (site._1 > first) then
        sites.push((first, last))
        added = true
      end
      sites.push(site)
    end
    if not added then sites.push((first, last)) end
    _sites = sites

  fun ref add_all(that: _CallSites box) =>
    for (first, last) in that._sites.values() do add(first, last) end

  fun to_json(): JSONArray =>
    var result = JSONArray
    for (first, last) in _sites.values() do
      result =
        result.push(
          LspPositionRange(
            LspPosition.from_ast_pos(first),
            LspPosition.from_ast_pos_end(last)).to_json())
    end
    result

class ref _IncomingCallCollector is ASTVisitor
  """
  AST visitor that collects all call sites of a target method across all
  modules, grouped by the caller.
  """
  let _paths: ClientPaths box
  // FilePosition-based identity rather than pointer equality so that trait
  // default bodies grafted onto concrete types (different AST pointers,
  // same file+position) are correctly matched.
  let _target_id: FilePosition val
  // Name prefilter: definitions() is expensive (recursive type-table descent,
  // uncached). Skip it when the call-ref identifier name doesn't match the
  // target method name.
  let _target_name: String val
  // Maps the identity (file+position) of a caller to its AST and its calls.
  // The caller is a method, a type, or the type made for a literal.
  let _callers: Map[String, (AST val, _CallSites ref)]
  let _seen_ranges: Set[String]
  // Maps the identity of the type made for a literal to the caller that has the
  // literal, which can be the type of another literal.
  let _literals: Map[String, AST val] = Map[String, AST val]

  new ref create(target: AST val, paths: ClientPaths box) =>
    _paths = paths
    let target_file =
      try
        target.source_file() as String val
      else
        ""
      end
    _target_id = FilePosition(target.position(), target_file)
    _target_name =
      try
        target(1)?.token_value() as String val
      else
        ""
      end
    _callers = Map[String, (AST val, _CallSites ref)].create()
    _seen_ranges = Set[String].create()

  fun ref visit(ast: AST box): VisitResult =>
    if not CallHierarchy._is_call_ref(ast.id()) then
      return Continue
    end

    match CallHierarchy._literal_type(ast)
    | let literal: AST =>
      match _caller(ast)
      | let caller: AST val =>
        _literals.insert_if_absent(CallHierarchy._key(literal), caller)
      end
      return Continue
    end

    if CallHierarchy._is_synthetic_newref(ast) then
      return Continue
    end

    // Name prefilter: skip definitions() when the call-ref identifier doesn't
    // match the target. ASTIdentifier.identifier_node is cheap; definitions()
    // is not.
    if _target_name.size() > 0 then
      let ident = ASTIdentifier.identifier_node(ast)
      let call_name =
        try
          ident.token_value() as String
        else
          ""
        end
      if call_name != _target_name then
        return Continue
      end
    end

    var matches = false
    for def in ast.definitions().values() do
      let def_file =
        try
          def.source_file() as String val
        else
          ""
        end
      if FilePosition(def.position(), def_file) == _target_id then
        matches = true
        break
      end
    end
    if not matches then
      return Continue
    end

    let caller =
      match \exhaustive\ _caller(ast)
      | let m: AST val => m
      | None => return Continue
      end

    // Get the call site range (position of the method name identifier).
    let hl_node = ASTIdentifier.identifier_node(ast)
    (let start_pos, let end_pos) = hl_node.span()
    let node_file =
      try
        hl_node.source_file() as String val
      else
        ""
      end
    // Start position alone is sufficient for deduplication: two syntactically
    // distinct call expressions cannot start at the same file/line/column.
    let range_key: String val =
      recover val
        String
          .> append(node_file)
          .> push(':')
          .> append(start_pos.line().string())
          .> push(':')
          .> append(start_pos.column().string())
      end
    if _seen_ranges.contains(range_key) then
      return Continue
    end
    _seen_ranges.set(range_key)

    let caller_key = CallHierarchy._key(caller)
    try
      (_callers(caller_key)?)._2.add(start_pos, end_pos)
    else
      let sites: _CallSites ref = _CallSites .> add(start_pos, end_pos)
      _callers(caller_key) = (caller, sites)
    end

    Continue

  fun _caller(node: AST box): (AST val | None) =>
    """
    Return the method that has `node`. For the initializer of a field, return
    the type that has the field. For a lambda, return the type that the compiler
    made for it, because the method isn't known until the walk is complete.
    Return None if there is no caller.
    """
    try
      var in_initializer = false
      var cur = node.parent() as AST
      while true do
        if CallHierarchy._is_field_initializer(cur) then
          in_initializer = true
        elseif CallHierarchy._is_method(cur.id()) then
          let entity = CallHierarchy._entity_of(cur)?
          let caller =
            if in_initializer or CallHierarchy._is_lambda(entity) then
              entity
            else
              cur
            end
          return AST(caller.raw, caller.strtab)
        end
        cur = cur.parent() as AST
      end
    end
    None

  fun _written_caller(caller: AST val): AST val =>
    """
    Return the method or the type that has the literal if `caller` is the type
    made for one. Otherwise return `caller`.
    """
    var result' = caller
    try
      // A literal can be inside another one, but not inside itself.
      while DocumentSymbols.is_synthetic_entity(result') do
        result' = _literals(CallHierarchy._key(result'))?
      end
    end
    result'

  fun ref result(): JSONArray =>
    let callers = Map[String, (AST val, _CallSites ref)]
    for (found, sites) in _callers.values() do
      let caller = _written_caller(found)
      let key = CallHierarchy._key(caller)
      try
        callers(key)?._2.add_all(sites)
      else
        callers(key) = (caller, sites)
      end
    end
    var arr = JSONArray
    for (caller, sites) in callers.values() do
      match CallHierarchy._build_item(caller, _paths)
      | let item: JSONObject =>
        arr =
          arr.push(
            JSONObject
              .update("from", item)
              .update("fromRanges", sites.to_json()))
      end
    end
    arr

class ref _OutgoingCallCollector is ASTVisitor
  """
  AST visitor that collects all methods that a method, or the initializers of
  the fields of a type, call. They are grouped by callee, with the call site
  ranges within the caller.

  Note: calls inside inherited trait default bodies are not visible here
  because AST.visit skips inherited code (`AST.is_inherited_code()`), in any
  file. This is intentional — those calls belong to the trait's own
  hierarchy, not the concrete method's.
  """
  let _method_file: String
  let _paths: ClientPaths box
  // Maps callee method identity (file+position) to (method_ast, call_ranges).
  let _callees: Map[String, (AST val, _CallSites ref)]
  let _seen_ranges: Set[String]
  // Whether to collect the calls in the initializers of fields, or those
  // outside of them.
  var _initializers: Bool
  // How many initializers the visit is inside of.
  var _initializer_depth: USize = 0

  new ref create(
    method_file: String,
    paths: ClientPaths box,
    initializers: Bool)
  =>
    _initializers = initializers
    _method_file = method_file
    _paths = paths
    _callees = Map[String, (AST val, _CallSites ref)].create()
    _seen_ranges = Set[String].create()

  fun ref visit(ast: AST box): VisitResult =>
    if CallHierarchy._is_field_initializer(ast) then
      _initializer_depth = _initializer_depth + 1
      return Continue
    end

    if _initializers != (_initializer_depth > 0) then
      return Continue
    end

    if not CallHierarchy._is_call_ref(ast.id()) then
      return Continue
    end

    match CallHierarchy._literal_type(ast)
    | let literal: AST =>
      _visit_literal(literal)
      return Continue
    end

    if CallHierarchy._is_synthetic_newref(ast) then
      return Continue
    end

    // Deduplicate by call site before iterating definitions.
    let hl_node = ASTIdentifier.identifier_node(ast)
    (let start_pos, let end_pos) = hl_node.span()
    let range_key: String val =
      recover val
        String
          .> append(_method_file)
          .> push(':')
          .> append(start_pos.line().string())
          .> push(':')
          .> append(start_pos.column().string())
      end
    if _seen_ranges.contains(range_key) then
      return Continue
    end
    _seen_ranges.set(range_key)

    // Record an edge for every concrete definition (handles polymorphic
    // dispatch where one call site resolves to multiple implementations).
    for def in ast.definitions().values() do
      if CallHierarchy._is_method(def.id()) then
        let callee_key = CallHierarchy._key(def)
        try
          (_callees(callee_key)?)._2.add(start_pos, end_pos)
        else
          let sites: _CallSites ref =
            _CallSites .> add(start_pos, end_pos)
          _callees(callee_key) = (def, sites)
        end
      end
    end

    Continue

  fun ref leave(ast: AST box): VisitResult =>
    if CallHierarchy._is_field_initializer(ast) then
      _initializer_depth = _initializer_depth - 1
    end
    Continue

  fun ref _visit_literal(literal: AST) =>
    """
    Collect the calls in the body of a lambda, or in the initializers of an
    object literal.
    """
    if CallHierarchy._is_lambda(literal) then
      try
        for member in literal(4)?.children() do
          if member.id() != TokenIds.tk_fun() then continue end
          if literal.has_annotation("ponyint_partial_app") then
            // The parameters have copies of the default values of the applied
            // method.
            member(7)?.visit(this)
          else
            member.visit(this)
          end
        end
      end
    else
      let initializers = _initializers = true
      let depth = _initializer_depth = 0
      literal.visit(this)
      _initializers = initializers
      _initializer_depth = depth
    end

  fun ref result(): JSONArray =>
    var arr = JSONArray
    for (callee, sites) in _callees.values() do
      match CallHierarchy._build_item(callee, _paths)
      | let item: JSONObject =>
        arr =
          arr.push(
            JSONObject
              .update("to", item)
              .update("fromRanges", sites.to_json()))
      end
    end
    arr
