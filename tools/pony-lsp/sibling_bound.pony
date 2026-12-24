use "pony_compiler"

primitive SiblingBound
  """
  Finds where the closest sibling that is written after a node starts. Each
  version of a specialized method counts as a sibling. Methods that a type
  inherits and types that the compiler made don't count, because they are
  written somewhere else. A part that isn't written doesn't count either.

  Pass as `max_pos` to `ASTSourceSpan` to cap span computation at the
  start of that sibling. This prevents synthesized-constructor end-bleed: ponyc
  positions synthesized default constructors at the start of the next entity,
  so capping at the sibling start excludes those tokens from the current
  node's computed span.
  """
  fun apply(n: AST box): (Position | None) =>
    """
    Return the start position of the closest sibling that is written after `n`,
    or None if there is none.
    """
    let n_source =
      match \exhaustive\ n.source_file()
      | let sf: String val => sf
      | None => return None
      end
    var node = n
    try
      // The versions of a specialized method are in a group.
      let parent = n.parent() as AST
      if parent.id() == TokenIds.tk_methodgroup() then node = parent end
    end
    let siblings = try (node.parent() as AST).children() else return None end
    var past_node = false
    var bound: (Position | None) = None
    for sibling in siblings do
      if sibling == node then past_node = true end
      if sibling == n then continue end
      // `tk_none` stands for something that isn't written.
      if sibling.id() == TokenIds.tk_none() then continue end
      if SourceText.is_added_none(sibling) then continue end
      // A group is in the place of its first version. The others can be written
      // after `n`, even if the group is before `n`.
      if past_node or (sibling.id() == TokenIds.tk_methodgroup()) then
        for version in Members.versions(sibling).values() do
          if
            (not version.is_inherited_code()) and
            (not DocumentSymbols.is_synthetic_entity(version))
          then
            match _sibling_pos(version, n, n_source)
            | let next: Position =>
              bound =
                match \exhaustive\ bound
                | let closest: Position =>
                  if next < closest then next else closest end
                | None => next
                end
            end
          end
        end
      end
    end
    bound

  fun _sibling_pos(
    child: AST box,
    n: AST box,
    n_source: String val)
    : (Position | None)
  =>
    """
    Returns `child.position()` if `child` is from the same source file as `n`
    and its position strictly follows `n`'s position, otherwise None.
    """
    let child_pos = child.position()
    if child_pos <= n.position() then
      return None
    end
    match \exhaustive\ child.source_file()
    | let sf: String val if sf == n_source => child_pos
    | let _: (String val | None) => None
    end
