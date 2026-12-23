primitive DefaultValueSource
  """
  Finds the source text of default values. Operates on raw String content.
  """

  fun apply(src: String box, line: USize, col: USize): (String | None) =>
    """
    Return the text of the default value of the parameter or type parameter
    whose name starts at (line, col), both 1-based. Comments before and after it
    are left out. The text is `...` if it has more than one line. Return None if
    there is no default value, or if a literal or a comment isn't closed.
    """
    try
      let equals = _scan(src, _offset(src, line, col)?, true)?
      let default_start = _skip_space(src, equals + 1)?
      let default_end = _scan(src, default_start, false)?
      let text: String =
        src.substring(default_start.isize(), default_end.isize())
      if text.contains("\n") then "..." else _valid_utf8(text) end
    end

  fun _offset(src: String box, line: USize, col: USize): USize ? =>
    let line_start =
      if line > 1 then src.find("\n" where nth = line - 2)? + 1 else 0 end
    line_start.usize() + (col - 1)

  fun _scan(src: String box, start: USize, to_equals: Bool): USize ? =>
    """
    Scan a parameter from `start`. If `to_equals` is true, return the index of
    its `=`. Otherwise, return the index after its last character, without the
    space and comments after that. The parameter ends at a comma or a closing
    bracket. Text in brackets, literals, comments and annotations doesn't count,
    and neither do the commas between `with` and `do`. Errors if there is no `=`
    to return, or if something isn't closed.
    """
    var i = start
    var last = start
    var depth: USize = 0
    var withs: USize = 0
    while i < src.size() do
      let c = src(i)?
      if _is_comment(src, i) then
        i = _skip_comment(src, i)?
        continue
      elseif c == '"' then
        i = _skip_string(src, i)?
        last = i
        continue
      elseif (c == '\'') or (c == '\\') then
        i = _skip_quoted(src, i, c)?
        last = i
        continue
      elseif _is_in_name(c) then
        let word_end = _skip_name(src, i)
        if depth == 0 then
          match src.substring(i.isize(), word_end.isize())
          | "with" => withs = withs + 1
          | "do" if withs > 0 => withs = withs - 1
          end
        end
        i = word_end
        last = i
        continue
      elseif (c == '(') or (c == '[') or (c == '{') then
        depth = depth + 1
      elseif (c == ')') or (c == ']') or (c == '}') then
        if depth == 0 then break end
        depth = depth - 1
      elseif (depth == 0) and (withs == 0) then
        if c == ',' then break end
        if to_equals and (c == '=') then return i end
      end
      i = i + 1
      if not _is_space(c) then last = i end
    end
    if to_equals then error end
    last

  fun _at(src: String box, i: USize, c: U8): Bool =>
    try src(i)? == c else false end

  fun _is_space(c: U8): Bool =>
    (c == ' ') or (c == '\t') or (c == '\n') or (c == '\r')

  fun _is_comment(src: String box, i: USize): Bool =>
    _at(src, i, '/') and (_at(src, i + 1, '/') or _at(src, i + 1, '*'))

  fun _is_in_name(c: U8): Bool =>
    ((c >= 'a') and (c <= 'z')) or ((c >= 'A') and (c <= 'Z')) or
      ((c >= '0') and (c <= '9')) or (c == '_')

  fun _skip_name(src: String box, start: USize): USize =>
    """
    Return the index after the name, keyword or number at `start`. A name can
    have a `'` at the end.
    """
    var i = start
    while try _is_in_name(src(i)?) or (src(i)? == '\'') else false end do
      i = i + 1
    end
    i

  fun _skip_space(src: String box, start: USize): USize ? =>
    """
    Return the index after the space and the comments at `start`.
    """
    var i = start
    while true do
      if _is_comment(src, i) then
        i = _skip_comment(src, i)?
      elseif try _is_space(src(i)?) else false end then
        i = i + 1
      else
        break
      end
    end
    i

  fun _skip_comment(src: String box, start: USize): USize ? =>
    """
    Return the index after the comment at `start`. Block comments can be nested.
    """
    if _at(src, start + 1, '/') then
      return
        try src.find("\n", start.isize())?.usize() else src.size() end
    end
    var i = start + 2
    var depth: USize = 1
    while depth > 0 do
      let c = src(i)?
      if (c == '/') and _at(src, i + 1, '*') then
        depth = depth + 1
        i = i + 2
      elseif (c == '*') and _at(src, i + 1, '/') then
        depth = depth - 1
        i = i + 2
      else
        i = i + 1
      end
    end
    i

  fun _skip_string(src: String box, start: USize): USize ? =>
    """
    Return the index after the string literal at `start`.
    """
    if not (_at(src, start + 1, '"') and _at(src, start + 2, '"')) then
      return _skip_quoted(src, start, '"')?
    end
    // A triple-quoted string can end with more than three quotes.
    var i = src.find("\"\"\"", (start + 3).isize())?.usize() + 3
    while _at(src, i, '"') do i = i + 1 end
    i

  fun _skip_quoted(src: String box, start: USize, quote: U8): USize ? =>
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

  fun _valid_utf8(text: String): String =>
    """
    Return `text` with a replacement character for each invalid byte. A string
    literal can have any bytes in it, but the protocol only allows UTF-8.
    """
    let result = recover String(text.size()) end
    for char in text.runes() do result.push_utf32(char) end
    consume result
