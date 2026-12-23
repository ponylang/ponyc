primitive SourceScanner
  """
  Finds the ends of comments, literals and names in source text. Operates on raw
  String content. Positions are indexes in it.
  """
  fun offset(src: String box, line: USize, col: USize): USize ? =>
    """
    Return the index of the character at (line, col), both 1-based.
    """
    let line_start =
      if line > 1 then src.find("\n" where nth = line - 2)? + 1 else 0 end
    line_start.usize() + (col - 1)

  fun at(src: String box, i: USize, c: U8): Bool =>
    """
    Return whether the character at `i` is `c`.
    """
    try src(i)? == c else false end

  fun is_space(c: U8): Bool =>
    """
    Return whether `c` is a space, a tab or a part of a line end.
    """
    (c == ' ') or (c == '\t') or (c == '\n') or (c == '\r')

  fun is_comment(src: String box, i: USize): Bool =>
    """
    Return whether a comment starts at `i`.
    """
    at(src, i, '/') and (at(src, i + 1, '/') or at(src, i + 1, '*'))

  fun is_in_name(c: U8): Bool =>
    """
    Return whether `c` can be in a name, a keyword or a number.
    """
    ((c >= 'a') and (c <= 'z')) or ((c >= 'A') and (c <= 'Z')) or
      ((c >= '0') and (c <= '9')) or (c == '_')

  fun skip_name(src: String box, start: USize): USize =>
    """
    Return the index after the name, keyword or number at `start`. A name can
    have a `'` at the end.
    """
    var i = start
    while try is_in_name(src(i)?) or (src(i)? == '\'') else false end do
      i = i + 1
    end
    i

  fun skip_space(src: String box, start: USize): USize ? =>
    """
    Return the index after the space and the comments at `start`.
    """
    var i = start
    while true do
      if is_comment(src, i) then
        i = skip_comment(src, i)?
      elseif try is_space(src(i)?) else false end then
        i = i + 1
      else
        break
      end
    end
    i

  fun skip_comment(src: String box, start: USize): USize ? =>
    """
    Return the index after the comment at `start`. Block comments can be nested.
    """
    if at(src, start + 1, '/') then
      return
        try src.find("\n", start.isize())?.usize() else src.size() end
    end
    var i = start + 2
    var depth: USize = 1
    while depth > 0 do
      let c = src(i)?
      if (c == '/') and at(src, i + 1, '*') then
        depth = depth + 1
        i = i + 2
      elseif (c == '*') and at(src, i + 1, '/') then
        depth = depth - 1
        i = i + 2
      else
        i = i + 1
      end
    end
    i

  fun skip_string(src: String box, start: USize): USize ? =>
    """
    Return the index after the string literal at `start`.
    """
    if not (at(src, start + 1, '"') and at(src, start + 2, '"')) then
      return skip_quoted(src, start, '"')?
    end
    // A triple-quoted string can end with more than three quotes.
    var i = src.find("\"\"\"", (start + 3).isize())?.usize() + 3
    while at(src, i, '"') do i = i + 1 end
    i

  fun skip_quoted(src: String box, start: USize, quote: U8): USize ? =>
    """
    Return the index after the string literal, character literal or annotation
    at `start`, which begins and ends with `quote`. A literal can have a `quote`
    after a backslash.
    """
    var i = start + 1
    while src(i)? != quote do
      i = i + if src(i)? == '\\' then 2 else 1 end
    end
    i + 1
