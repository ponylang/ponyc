actor _LineSink is OutStream
  embed _buf: String ref = String
  var _finished_runner: (_Runner | None) = None
  var _finished_idx: USize = 0

  be print(data: ByteSeq) =>
    if _check_open() then
      _buf.append(data)
      _buf.push('\n')
    end

  be write(data: ByteSeq) =>
    if _check_open() then
      _buf.append(data)
    end

  be printv(data: ByteSeqIter) =>
    if _check_open() then
      for chunk in data.values() do
        _buf.append(chunk)
        _buf.push('\n')
      end
    end

  be writev(data: ByteSeqIter) =>
    if _check_open() then
      for chunk in data.values() do
        _buf.append(chunk)
      end
    end

  be flush() =>
    None

  be finish(expected: String, runner: _Runner, idx: USize) =>
    _finished_runner = runner
    _finished_idx = idx
    let actual: String val = _buf.clone()
    if actual == expected then
      runner.done(idx, true, "")
    else
      let shown =
        if actual.size() > 1024 then
          actual.substring(0, 1024) + "..."
        else
          actual
        end
      runner.done(
        idx,
        false,
        "output mismatch (got " + actual.size().string() +
        " bytes, expected " + expected.size().string() +
        ")\nexpected:\n" + expected + "actual:\n" + shown)
    end

  fun _check_open(): Bool =>
    match _finished_runner
    | let runner: _Runner =>
      runner.done(_finished_idx, false, "unexpected output after finish")
      false
    else
      true
    end
