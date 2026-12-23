use "pony_compiler"

class Columns
  """
  Converts positions in a file between the compiler and the client, and between
  the compiler and an index in the text. The compiler counts columns in bytes
  from 1. The client counts them in UTF-16 code units from 0. After the end of a
  line, each byte counts as one code unit.
  """
  let source: String box
  // The last line that was looked for, and the index of its first character.
  // Most of the time, the next one is close to it.
  var _line: USize = 1
  var _line_start: USize = 0

  new create(node: AST box) =>
    """
    Create for the file of `node`.
    """
    source = try node.source_contents() as String box else "" end

  new from_text(source': String box) =>
    source = source'

  fun ref range(first: Position, last: Position): LspPositionRange =>
    """
    Return the range for the client from the character at `first` to the one at
    `last`. The end of a range is after its last character.
    """
    let start = try first.column() -? 1 else 0 end
    LspPositionRange(
      LspPosition(_client_line(first), units(first.line(), start)),
      LspPosition(_client_line(last), units(last.line(), last.column())))

  fun ref ast_position(line: I64, column: I64): Position =>
    """
    Return the position for the compiler of the character that the client has at
    `line` and `column`. No character has a column under 1, so that's the
    result if `column` is negative.
    """
    let line' = USize.from[I64](line + 1)
    if column < 0 then return Position(line', 0) end
    Position(line', bytes(line', USize.from[I64](column)) + 1)

  fun ref units(line: USize, bytes': USize): USize =>
    """
    Return the number of code units in the first `bytes'` bytes of `line`, which
    counts from 1. If they end in the middle of a character, it counts.
    """
    let from = _find_line(line)
    var count: USize = 0
    var i: USize = 0
    while i < bytes' do
      (let size, let units') =
        try _character(from + i)? else return count + (bytes' - i) end
      count = count + units'
      i = i + size
    end
    count

  fun ref bytes(line: USize, units': USize): USize =>
    """
    Return the number of bytes in the first `units'` code units of `line`, which
    counts from 1. If they end in the middle of a character, it doesn't count.
    """
    let from = _find_line(line)
    var count: USize = 0
    var i: USize = 0
    while i < units' do
      (let size, let size') =
        try _character(from + count)? else return count + (units' - i) end
      i = i + size'
      if i <= units' then count = count + size end
    end
    count

  fun ref index(position: Position): USize =>
    """
    Return the index in the text of the character at `position`.
    """
    _find_line(position.line()) + (position.column() - 1)

  fun ref position_at(index': USize): Position =>
    """
    Return the position of the character at `index'`.
    """
    while _line_start > index' do _find_line(_line - 1) end
    while
      let next = _find_line(_line + 1)
      (next <= index') and (next < source.size())
    do
      None
    end
    if _line_start > index' then _find_line(_line - 1) end
    Position(_line, (index' - _line_start) + 1)

  fun _client_line(position: Position): USize =>
    try position.line() -? 1 else 0 end

  fun _character(i: USize): (USize, USize) ? =>
    """
    Return the number of bytes and the number of code units of the character at
    `i`. A byte that isn't valid in UTF-8 counts as one character.
    Errors at the end of a line.
    """
    (let char, let size) = source.utf32(i.isize())?
    if char == '\n' then error end
    (size.usize(), if char > 0xFFFF then 2 else 1 end)

  fun ref _find_line(line: USize): USize =>
    """
    Return the index of the first character of `line`, or the size of the text
    if there is no such line.
    """
    while _line < line do
      var i = _line_start
      while try source(i)? != '\n' else return source.size() end do
        i = i + 1
      end
      _line_start = i + 1
      _line = _line + 1
    end
    while _line > line.max(1) do
      var i = _line_start - 1
      while try source(i -? 1)? != '\n' else false end do i = i - 1 end
      _line_start = i
      _line = _line - 1
    end
    _line_start
