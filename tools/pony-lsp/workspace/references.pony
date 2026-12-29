use ".."
use "collections"
use "pony_compiler"

primitive References
  """
  Finds occurrences of a symbol across the workspace.
  """
  fun collect(
    node: _NameAtCursor,
    modules: Map[String, ModuleState] box,
    include_declaration: Bool,
    paths: ClientPaths box): Array[LspLocation]
  =>
    """
    Return the source locations of the symbol at `node`. A named argument
    refers to its parameter. Pass `include_declaration = false` to exclude
    declarations. A capture without an initializer still counts as a read.
    """
    match \exhaustive\ _ResolveASTTarget(node)
    | let target: _ReferenceTarget =>
      target.join_bindings({(v) => _WorkspaceWalk(modules, v) }, false)
      target.join_versions({(visitor) => _WorkspaceWalk(modules, visitor) })
      collect_target(target, modules, include_declaration, paths, false)
    | None => []
    end

  fun collect_target(
    target: _ReferenceTarget,
    modules: Map[String, ModuleState] box,
    include_declaration: Bool,
    paths: ClientPaths box,
    only_names: Bool): Array[LspLocation]
  =>
    """
    Return the occurrences of `target` with all its declarations known.
    Pass `only_names = true` to exclude calls that omit the method name.
    """
    let collector = _ReferenceCollector(target, paths, only_names)
    if not include_declaration then
      // A shorthand capture reads the outer name where it declares the field.
      for declaration in target.declarations.values() do
        if target.is_capture_read(declaration) then continue end
        try
          let decl_file = declaration.source_file() as String val
          (let decl_start, _) = _NameRange(declaration)
          collector.exclude(
            recover val
              decl_file + ":" +
              decl_start.line().string() + ":" +
              decl_start.column().string()
            end)
        end
      end
    end

    _WorkspaceWalk(modules, SkipUnwrittenTypes(collector))
    collector.locations()

class ref _ReferenceCollector is ASTVisitor
  """
  AST visitor that collects the source locations of all nodes that resolve to a
  given target, across all modules.
  """
  let _target: _ReferenceTarget
  let _has_parameter: Bool
  let _paths: ClientPaths box
  let _only_names: Bool
  let _results: Array[LspLocation] ref
  let _seen: Set[String]

  new ref create(
    target: _ReferenceTarget,
    paths: ClientPaths box,
    only_names: Bool)
  =>
    _target = target
    _has_parameter = target.has_parameter()
    _paths = paths
    _only_names = only_names
    _results = Array[LspLocation].create()
    _seen = Set[String].create()

  fun ref exclude(key: String) =>
    """
    Pre-mark a key as seen so that results at that position are suppressed.
    Used to exclude the declaration site when includeDeclaration = false.
    """
    _seen.set(key)

  fun ref visit(ast: AST box): VisitResult =>
    // Skip synthetic tk_this nodes: their definitions() resolve to the
    // enclosing class entity, causing all implicit receivers inside a
    // class to spuriously match when targeting that class.
    if ast.id() == TokenIds.tk_this() then
      return Continue
    end

    if _has_parameter and (ast.id() == TokenIds.tk_call()) then
      for arg in _target.named_arguments(ast).values() do
        _add(ast, arg.first, arg.last)
      end
    end

    if _target.matches(ast) then
      // The compiler adds some declarations, and they have no name in the
      // source.
      if
        (_only_names or _target.is_declaration(ast)) and
        (not _NameRange.is_written(ast))
      then
        return Continue
      end
      let hl_node = ASTIdentifier.identifier_node(ast)
      (let start_pos, let end_pos) = _NameRange(ast)
      _add(hl_node, start_pos, end_pos)
    end
    Continue

  fun ref _add(hl_node: AST box, start_pos: Position, end_pos: Position) =>
    let file: String val =
      try
        hl_node.source_file() as String val
      else
        return
      end
    // A grafted node retains its original source file across packages.
    let key: String val =
      recover val
        file + ":" + start_pos.line().string() +
        ":" + start_pos.column().string()
      end
    if not _seen.contains(key) then
      _seen.set(key)
      _results.push(
        LspLocation(
          _paths.to_uri(file),
          Columns(hl_node).range(start_pos, end_pos)))
    end

  fun ref locations(): Array[LspLocation] =>
    _results
