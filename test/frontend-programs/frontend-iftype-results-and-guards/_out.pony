class ref _SyncOut
  let _lines: Array[String] ref = Array[String]

  fun ref push(label: String, msg: String) =>
    _lines.push(label + ": " + msg)

  fun ref exit(label: String, code: I32) =>
    _lines.push(label + ": " + code.string())

  fun ref into_val(): Array[String] val =>
    let n = _lines.size()
    let res = recover iso Array[String](n) end
    for l in _lines.values() do
      res.push(l)
    end
    consume res

actor _Collector
  let _env: Env
  let _async_total: USize
  var _sync_lines: (Array[String] val | None) = None
  let _async_slots: Array[(String | None)]
  var _async_received: USize = 0
  var _failed: Bool = false

  new create(env: Env, async_total: USize) =>
    _env = env
    _async_total = async_total
    _async_slots = Array[(String | None)].init(None, async_total)

  be sync_done(lines: Array[String] val) =>
    match _sync_lines
    | None =>
      _sync_lines = lines
      _maybe_flush()
    else
      _fail("duplicate sync_done")
    end

  be record(idx: USize, label: String, msg: String) =>
    if idx >= _async_total then
      _fail("out-of-range async slot " + idx.string())
      return
    end
    try
      match _async_slots(idx)?
      | None =>
        _async_slots(idx)? = label + ": " + msg
        _async_received = _async_received + 1
        _maybe_flush()
      else
        _fail("duplicate async slot " + idx.string())
      end
    else
      _fail("slot indexing error " + idx.string())
    end

  fun ref _fail(msg: String) =>
    _failed = true
    _env.out.print("COLLECTOR ERROR: " + msg)
    _env.exitcode(1)

  fun ref _maybe_flush() =>
    if _failed then return end
    match _sync_lines
    | let lines: Array[String] val =>
      if _async_received == _async_total then
        for l in lines.values() do
          _env.out.print(l)
        end
        for slot in _async_slots.values() do
          match slot
          | let s: String => _env.out.print(s)
          end
        end
      end
    end
