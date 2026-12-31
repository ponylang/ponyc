primitive _Route
  fun safe(c: U8): Bool =>
    ((c >= 'a') and (c <= 'z')) or ((c >= 'A') and (c <= 'Z')) or
      ((c >= '0') and (c <= '9')) or (c == '-') or (c == '_')

  fun slug(name: String): String =>
    _encode(name, '~', false)

  fun markdown(path: String): String =>
    // Keep the directory separators and extension in a raw MkDocs path.
    _encode(path, '%', true)

  fun _encode(name: String, marker: U8, path: Bool): String =>
    let hex = "0123456789ABCDEF"
    let result = recover iso String(name.size()) end
    for c in name.values() do
      if safe(c) or (path and ((c == '/') or (c == '.'))) then
        result.push(c)
      else
        result.push(marker)
        try
          result.push(hex(c.usize() >> 4)?)
          result.push(hex(c.usize() and 15)?)
        else
          _Unreachable()
        end
      end
    end
    consume result
