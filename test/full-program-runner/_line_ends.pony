primitive _LineEnds
  """
  Reads a line end written as LF, CRLF, or CRLF with more carriage returns in
  front, as Windows produces when it adds a carriage return to a line end that
  already has one, as a single LF.
  """
  fun normalize(text: String box): String val =>
    """
    `text` with each run of carriage returns followed by a line feed made a
    single line feed. A carriage return that isn't followed, after more
    carriage returns, by a line feed is kept.
    """
    let out = recover String(text.size()) end
    var pending: USize = 0

    for c in text.values() do
      if c == '\r' then
        pending = pending + 1
      elseif c == '\n' then
        out.push('\n')
        pending = 0
      else
        while pending > 0 do
          out.push('\r')
          pending = pending - 1
        end
        out.push(c)
      end
    end

    while pending > 0 do
      out.push('\r')
      pending = pending - 1
    end

    consume out
