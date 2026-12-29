use ".."
use "collections"
use "files"
use "json"
use "pony_compiler"

primitive Rename
  """
  Builds a WorkspaceEdit for renaming all occurrences of a symbol across all
  modules in the workspace.
  """
  fun collect(
    node: _NameAtCursor,
    modules: Map[String, ModuleState] box,
    new_name: String,
    workspace_folders: WorkspaceFolders,
    paths: ClientPaths box)
    : (JSONObject val | String val)
  =>
    """
    Walk all module ASTs across all modules and return a WorkspaceEdit mapping
    each file URI to the TextEdit[] needed to rename every occurrence of the
    symbol at `node` to `new_name`.

    A call that doesn't have the name of the method, such as `Foo(1)` for
    `create`, stays as it is.

    Returns a String error message if the symbol cannot be renamed. See
    `target_of`.
    """
    let target =
      match \exhaustive\ target_of(node, modules, workspace_folders)
      | let t: _ReferenceTarget => t
      | let message: String => return message
      end

    // Collect all occurrences including the declaration.
    let locations =
      References.collect_target(target, modules, true, paths, true)

    // Group TextEdit objects by file URI and build the WorkspaceEdit.
    let by_uri = Map[String, Array[LspLocation]]
    for loc in locations.values() do
      try
        by_uri(loc.uri)?.push(loc)
      else
        by_uri(loc.uri) = Array[LspLocation].create() .> push(loc)
      end
    end

    var changes = JSONObject
    for (uri, locs) in by_uri.pairs() do
      var edits = JSONArray
      for loc in locs.values() do
        edits =
          edits.push(
            JSONObject
              .update("range", loc.range.to_json())
              .update("newText", new_name))
      end
      changes = changes.update(uri, edits)
    end
    JSONObject.update("changes", changes)

  fun target_of(
    node: _NameAtCursor,
    modules: Map[String, ModuleState] box,
    workspace_folders: WorkspaceFolders): (_ReferenceTarget | String val)
  =>
    """
    Return the symbol at `node` with all its declarations, including methods
    or parameters that must share its name. Return an error if the name or
    declaration is missing, if a declaration is outside the workspace or has
    no written name, or if assignment syntax requires the name `value`.
    """
    match node
    | let ast: AST box if not _NameRange.is_written(ast) =>
      return "Cannot rename: there is no name at this position"
    end
    let target =
      match \exhaustive\ _ResolveASTTarget(node)
      | let t: _ReferenceTarget => t
      | None => return "Cannot rename: the declaration can't be found"
      end
    if not target.is_declared() then
      return "Cannot rename: the declaration can't be found"
    end
    let own = target.declarations.size()
    if not target.join_bindings({(v) => _WorkspaceWalk(modules, v) }, true) then
      return "Cannot rename: assignment requires a parameter named 'value'"
    end
    target.join_same_named(modules)
    // Reject renames of symbols that aren't in the source of the workspace.
    for (i, declaration) in target.declarations.pairs() do
      let file: String val =
        try
          declaration.source_file() as String val
        else
          return "Cannot rename: symbol has no source location"
        end
      if not workspace_folders.contains(file) then
        return
          if i < own then
            "Cannot rename: symbol is defined outside the workspace"
          elseif declaration.id() == TokenIds.tk_param() then
            "Cannot rename: a parameter that has to have the same name is " +
              "outside the workspace"
          else
            "Cannot rename: a method that has to have the same name is " +
              "outside the workspace"
          end
      end
      if not _NameRange.is_written(declaration) then
        return
          if i < own then
            "Cannot rename: the compiler added this symbol"
          elseif declaration.id() == TokenIds.tk_param() then
            "Cannot rename: the compiler added a parameter that has to have " +
              "the same name"
          else
            "Cannot rename: the compiler added a method that has to have the " +
              "same name"
          end
      end
    end
    target

primitive _IsValidPonyIdentifier
  """
  Returns true if `name` is a syntactically valid Pony identifier:
  first character must be [a-zA-Z_], subsequent characters [a-zA-Z0-9_'].
  """
  fun apply(name: String): Bool =>
    if name.size() == 0 then
      return false
    end
    var first = true
    for c in name.values() do
      if first then
        first = false
        if not (((c >= 'a') and (c <= 'z')) or
                ((c >= 'A') and (c <= 'Z')) or
                (c == '_'))
        then
          return false
        end
      else
        if not (((c >= 'a') and (c <= 'z')) or
                ((c >= 'A') and (c <= 'Z')) or
                ((c >= '0') and (c <= '9')) or
                (c == '_') or (c == '\''))
        then
          return false
        end
      end
    end
    true
