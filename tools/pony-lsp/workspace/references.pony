use ".."
use "collections"
use "pony_compiler"

primitive References
  """
  Collects reference locations for a given AST node across all modules in the
  workspace, by walking every module AST and finding all nodes that resolve to
  the same definition.
  """
  fun collect(
    node: AST box,
    modules: Map[String, ModuleState] box,
    include_declaration: Bool,
    paths: ClientPaths box): Array[LspLocation]
  =>
    """
    Walk all module ASTs across all modules and return the source locations of
    all nodes that resolve to the same definition as `node`. Pass
    `include_declaration = false` to exclude the definition site itself.
    """
    match \exhaustive\ _ResolveASTTarget(node)
    | let target: _ReferenceTarget =>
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
    Return the source locations of all nodes that refer to `target`, which has
    all of its declarations already. Pass `only_names = true` to exclude the
    calls of a method that don't have its name.
    """
    let collector = _ReferenceCollector(target, paths, only_names)
    if not include_declaration then
      // Pre-populate the deduplication set with the declaration's key so that
      // the declaration site and any sub-nodes that produce the same span
      // are all blocked from appearing in the results.
      for declaration in target.declarations.values() do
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
      let file: String val =
        try
          hl_node.source_file() as String val
        else
          return Continue
        end
      // Deduplicate using the node's own source file (not the walking module's
      // file): a grafted node retains its original source, so this key is
      // stable across packages. Pre-excluded keys (declaration site) are in
      // _seen; file is included because modules across modules share line
      // numbers.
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
            LspPositionRange(
              LspPosition.from_ast_pos(start_pos),
              LspPosition.from_ast_pos_end(end_pos))))
      end
    end
    Continue

  fun ref locations(): Array[LspLocation] =>
    _results
