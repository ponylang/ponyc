use "pony_compiler"

primitive SiblingBound
  """
  Returns the start position of the next AST sibling of `n` that is written
  after it, or None if there is none. Methods that a type inherits and types
  that the compiler made don't count, because they are written somewhere else.

  Pass as `max_pos` to `ASTSourceSpan` to cap span computation at the next
  sibling's start. This prevents synthesized-constructor end-bleed: ponyc
  positions synthesized default constructors at the start of the next entity,
  so capping at the sibling start excludes those tokens from the current
  node's computed span.
  """
  fun apply(n: AST box): (Position | None) =>
    let n_source =
      match \exhaustive\ n.source_file()
      | let sf: String val => sf
      | None => return None
      end
    match n.parent()
    | let parent: AST box =>
      var past_n = false
      for child in parent.children() do
        if child == n then
          past_n = true
        elseif
          past_n and
          (not child.is_inherited_code()) and
          (not DocumentSymbols.is_synthetic_entity(child))
        then
          match _sibling_pos(child, n, n_source)
          | let next: Position => return next
          end
        end
      end
      // The versions of a specialized method are in a group.
      if parent.id() == TokenIds.tk_methodgroup() then
        return apply(parent)
      end
    end
    None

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
