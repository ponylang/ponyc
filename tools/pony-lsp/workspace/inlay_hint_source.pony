use ".."

primitive InlayHintSource
  """
  Pure source-text operations for inlay hint collection.
  All functions operate on raw String content and integer positions.
  """

  fun annotation_end(src: String box, start: USize): USize =>
    """
    Return the index of the first delimiter outside the type annotation.
    Stop at the start of an unclosed comment or at the end of the source
    if there is no delimiter.
    """
    var open: USize = 0
    var j = start
    while j < src.size() do
      if SourceScanner.is_comment(src, j) then
        j = try SourceScanner.skip_comment(src, j)? else return j end
        continue
      end
      match try src(j)? else return src.size() end
      | '(' | '[' | '{' => open = open + 1
      | ')' | ']' | '}' =>
        if open == 0 then return j end
        open = open - 1
      | '=' | ',' => if open == 0 then return j end
      end
      j = j + 1
    end
    src.size()

  fun scan_to_close_paren(src: String box, start: USize): USize ? =>
    """
    Return the index after the closing parenthesis of a function's parameters.
    Start after the function name. A default argument can contain parentheses
    in an expression, a comment or a literal.
    """
    var i = SourceScanner.parameters(src, start)? + 1
    var depth: USize = 1
    while depth > 0 do
      let c = src(i)?
      if SourceScanner.is_comment(src, i) then
        i = SourceScanner.skip_comment(src, i)?
      elseif c == '"' then
        i = SourceScanner.skip_string(src, i)?
      elseif (c == '\'') or (c == '\\') then
        i = SourceScanner.skip_quoted(src, i, c)?
      elseif SourceScanner.is_in_name(c) then
        i = SourceScanner.skip_name(src, i)
      else
        if c == '(' then depth = depth + 1 end
        if c == ')' then depth = depth - 1 end
        i = i + 1
      end
    end
    i
