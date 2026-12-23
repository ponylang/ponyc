use ".."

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
      let equals = _scan(src, SourceScanner.offset(src, line, col)?, true)?
      let default_start = SourceScanner.skip_space(src, equals + 1)?
      let default_end = _scan(src, default_start, false)?
      let text: String =
        src.substring(default_start.isize(), default_end.isize())
      if text.contains("\n") then "..." else _valid_utf8(text) end
    end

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
      if SourceScanner.is_comment(src, i) then
        i = SourceScanner.skip_comment(src, i)?
        continue
      elseif c == '"' then
        i = SourceScanner.skip_string(src, i)?
        last = i
        continue
      elseif (c == '\'') or (c == '\\') then
        i = SourceScanner.skip_quoted(src, i, c)?
        last = i
        continue
      elseif SourceScanner.is_in_name(c) then
        let word_end = SourceScanner.skip_name(src, i)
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
      if not SourceScanner.is_space(c) then last = i end
    end
    if to_equals then error end
    last

  fun _valid_utf8(text: String): String =>
    """
    Return `text` with a replacement character for each invalid byte. A string
    literal can have any bytes in it, but the protocol only allows UTF-8.
    """
    let result = recover String(text.size()) end
    for char in text.runes() do result.push_utf32(char) end
    consume result
