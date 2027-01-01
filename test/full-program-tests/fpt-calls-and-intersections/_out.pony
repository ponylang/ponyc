class ref _SyncOut
  let _lines: Array[String] ref = Array[String]

  fun ref push(label: String, msg: String) =>
    _lines.push(label + ": " + msg)

  fun any(): Bool =>
    _lines.size() > 0

  fun ref exit(label: String, code: I32) =>
    _lines.push(label + ": " + code.string())

  fun print_all(out: OutStream) =>
    for l in _lines.values() do
      out.print(l)
    end
