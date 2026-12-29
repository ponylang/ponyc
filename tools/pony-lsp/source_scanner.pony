primitive SourceScanner
  """
  Finds the ends of comments, literals, names, brackets and blocks in source
  text. Operates on raw String content. Positions are indexes in it.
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

  fun balance(src: String box, first: USize, last: USize): (USize, USize) ? =>
    """
    Return the indexes of the first and the last character of the code from
    `first` to `last`, with the other bracket for each bracket in it and the
    `end` of each block. What has something else in between is left out, such as
    a comment after an opening bracket. Errors if a comment or a literal in the
    code isn't closed.
    """
    // What is open: true for a block and false for a bracket.
    let open = Array[Bool]
    // How much is open where a case is, from its `|` to its guard, its `=>` or
    // the `else` of the `match`. The `if` of a guard has no `end`.
    var case: (USize | None) = None
    var closed: USize = 0
    var i = first
    while i <= last do
      let in_case =
        match \exhaustive\ case
        | let size: USize => open.size() == size
        | None => false
        end
      let c = src(i)?
      if is_comment(src, i) then
        i = skip_comment(src, i)?
      elseif c == '"' then
        i = skip_string(src, i)?
      elseif (c == '\'') or (c == '\\') then
        i = skip_quoted(src, i, c)?
      elseif is_in_name(c) then
        let next = skip_name(src, i)
        match src.substring(i.isize(), next.isize())
        | "if" => if in_case then case = None else open.push(true) end
        | "else" => if in_case then case = None end
        | "iftype" =>
          // As the guard of a method, it has no `then` and no `end`.
          if _has_then(src, next) then open.push(true) end
        | "ifdef" | "while" | "for" | "repeat" | "with" | "try" | "match"
        | "recover" | "object" => open.push(true)
        | "end" =>
          if try open(open.size() -? 1)? else false end then open.pop()? end
        end
        i = next
      else
        if _is_opening(c) then
          open.push(false)
        elseif _is_closing(c) then
          if try not open(open.size() -? 1)? else false end then
            open.pop()?
          else
            closed = closed + 1
          end
        elseif c == '|' then
          // A pattern can have a type with a `|`.
          if case is None then case = open.size() end
        elseif in_case and (c == '=') and at(src, i + 1, '>') then
          case = None
        end
        i = i + 1
      end
      match case
      | let size: USize if open.size() < size => case = None
      end
    end
    (_open_before(src, first, closed), _close_after(src, i, last, open)?)

  fun _has_then(src: String box, start: USize): Bool =>
    """
    Return whether there is a `then` after `start` before the next `=>`.
    """
    var i = start
    while i < src.size() do
      if is_comment(src, i) then
        i = try skip_comment(src, i)? else return false end
      elseif at(src, i, '=') and at(src, i + 1, '>') then
        return false
      else
        let next = skip_name(src, i)
        if src.substring(i.isize(), next.isize()) == "then" then
          return true
        end
        i = next.max(i + 1)
      end
    end
    false

  fun parameters(src: String box, start: USize): USize ? =>
    """
    Return the index of the `(` of the parameters of a method. `start` is after
    the name of the method, and there can be type parameters in between.
    """
    var depth: USize = 0
    var i = start
    while (depth > 0) or (src(i)? != '(') do
      if is_comment(src, i) then
        i = skip_comment(src, i)?
      else
        match src(i)?
        | '[' => depth = depth + 1
        | ']' => depth = depth -? 1
        end
        i = i + 1
      end
    end
    i

  fun _open_before(src: String box, first: USize, count: USize): USize =>
    """
    Return the index of the last of `count` opening brackets before `first`.
    """
    var result = first
    var left = count
    var i = first
    while left > 0 do
      i = try i -? 1 else break end
      let c = try src(i)? else break end
      if _is_opening(c) then
        result = i
        left = left - 1
      elseif not is_space(c) then
        break
      end
    end
    result

  fun _close_after(
    src: String box,
    start: USize,
    last: USize,
    open: Array[Bool])
    : USize ?
  =>
    """
    Close what is `open` from `start`. Return the index of the last character
    of that, or `last` if there is none. Before a closing bracket, there can be
    a part of the code that isn't in the AST, such as the capability of a
    lambda.
    """
    var result = last
    var i = start
    while open.size() > 0 do
      i = skip_space(src, i)?
      let next = skip_name(src, i)
      let word: String = src.substring(i.isize(), next.isize())
      if open(open.size() - 1)? then
        if word != "end" then break end
        i = next
      else
        match word
        | "iso" | "trn" | "ref" | "val" | "box" | "tag" =>
          i = next
          continue
        end
        let c = try src(i)? else break end
        if (c == '^') or (c == '!') or (c == '?') then
          i = i + 1
          continue
        end
        if not _is_closing(c) then break end
        i = i + 1
      end
      result = i - 1
      open.pop()?
    end
    result

  fun _is_opening(c: U8): Bool =>
    (c == '(') or (c == '[') or (c == '{')

  fun _is_closing(c: U8): Bool =>
    (c == ')') or (c == ']') or (c == '}')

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
    if quote == '\\' then
      // A comment or character literal can contain a backslash.
      while src(i)? != quote do
        let c = src(i)?
        if (c == '/') and is_comment(src, i) then
          i = skip_comment(src, i)?
        elseif is_in_name(c) then
          i = skip_name(src, i)
        elseif c == '\'' then
          i = skip_quoted(src, i, c)?
        else
          i = i + 1
        end
      end
      return i + 1
    end
    while src(i)? != quote do
      i = i + if src(i)? == '\\' then 2 else 1 end
    end
    i + 1
