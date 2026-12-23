use "json"
use "pony_compiler"

class val LspPositionRange
  """
  LSP range with inclusive start and exclusive end.
  """
  let _start: LspPosition
    """
    Inclusive start position.
    """
  let _end: LspPosition
    """
    Exclusive end position.
    """

  new val from_single_pos(pos: LspPosition) =>
    _start = pos
    _end = pos

  new val create(start_pos: LspPosition, end_pos: LspPosition) =>
    _start = start_pos
    _end = end_pos

  fun to_json(): JSONValue =>
    JSONObject
      .update("start", this._start.to_json())
      .update("end", this._end.to_json())

class val LspPosition
  """
  LSP position (zero-based line and character).
  """
  let _line: USize
    """
    Line position in a document (zero-based).
    """
  let _character: USize

  new val create(line': USize, character': USize) =>
    _line = line'
    _character = character'

  new val from_error(err: Error) =>
    """
    Convert the position of a compiler error to LSP position. The compiler keeps
    only the start of a line with more than 1023 bytes. After that, each byte
    counts as one code unit.
    """
    _line = try (err.position.line() -? 1) else 0 end
    let bytes = try (err.position.column() -? 1) else 0 end
    _character =
      match \exhaustive\ err.source_snippet
      | let line': String => Columns.from_text(line').units(1, bytes)
      | None => bytes
      end

  fun to_json(): JSONValue =>
    JSONObject
      .update("line", this._line.i64())
      .update("character", this._character.i64())

class val LspLocation
  """
  LSP location (URI and range).
  """
  let uri: String
  let range: LspPositionRange

  new val create(uri': String, range': LspPositionRange) =>
    uri = uri'
    range = range'

  fun to_json(): JSONValue =>
    JSONObject
      .update("uri", uri)
      .update("range", this.range.to_json())
