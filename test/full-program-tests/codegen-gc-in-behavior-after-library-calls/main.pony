"""
Checks that an actor can still collect garbage during a behavior after it has
called a library function, and that it can't after native code may have got a
pointer. Each case needs its own actor, because an actor that calls such a
function never collects during a behavior again.
"""
use "actor_pinning"
use "collections"
use "files"
use "format"
use "json"
use "runtime_info"
use "time"

use @unlisted_function[None]()
use @memcmp[I32](dst: Pointer[U8] tag, src: Pointer[U8] tag, len: USize)
use @pony_os_stdout[Pointer[U8]]()
use @pony_exitcode[None](code: I32)

interface val _Operation
  fun apply() ?

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    _numbers()
    _strings()
    _times()
    _files()
    _json()
    _others()
    _refusals()
    _PointerRoots(env, recover Array[U8].init(7, _Scratch.bytes()) end)

  fun _numbers() =>
    _collects("addc", {() ? => if U8(200).addc(100)._1 != 44 then error end })
    _collects("mulc", {() ? =>
      if not I32.max_value().mulc(2)._2 then error end
    })
    _collects("add_partial", {() ? => I64(1).add_partial(2)? })
    _collects("parse", {() ? => "12".usize()? })
    _collects("tan", {() ? => if F64(0).tan() != 0 then error end })
    _collects("atan2", {() ? => if F32(0).atan2(1) != 0 then error end })
    _collects("frexp", {() ? => if F64(8).frexp()._2 != 4 then error end })
    _collects("ldexp", {() ? => if F64(1).ldexp(3) != 8 then error end })
    _collects("F32.string", {() ? =>
      if F32(1.5).string() != "1.5" then error end
    })
    _collects("F64.string", {() ? =>
      if F64(1.5).string() != "1.5" then error end
    })
    _collects("Format.float", {() ? =>
      if Format.float[F64](1.5) != "1.5" then error end
    })
    _collects("String.f32", {() ? => if "1.5".f32()? != 1.5 then error end })
    _collects("String.f64", {() ? => if "1.5".f64()? != 1.5 then error end })

  fun _strings() =>
    _collects("shift", {() ? =>
      if "abc".clone().shift()? != 'a' then error end
    })
    _collects("unshift", {() ? =>
      let s = "bc".clone()
      s.unshift('a')
      if s != "abc" then error end
    })
    _collects("insert", {() ? =>
      if "ad".insert(1, "bc") != "abcd" then error end
    })
    _collects("insert_byte", {() ? =>
      let s = "ac".clone()
      s.insert_byte(1, 'b')
      if s != "abc" then error end
    })
    _collects("Pointer.hash", {() =>
      let p = "abc".cpointer()
      p.hash()
      p.hash64()
    })

  fun _times() =>
    _collects("Time.now", {() => Time.now() })
    _collects("Time.seconds", {() => Time.seconds() })
    _collects("Time.millis", {() => Time.millis() })
    _collects("Time.micros", {() => Time.micros() })
    _collects("Time.nanos", {() => Time.nanos() })
    // Some Linux systems for 32-bit ARM and RISC-V don't let a program read the
    // cycle counter.
    ifdef x86 or (arm and not ilp32) then
      _collects("Time.cycles", {() => Time.cycles() })
    end
    // Some 32-bit x86 processors don't have the instruction of `perf_end`.
    ifdef x86 and not ilp32 then
      _collects("Time.perf", {() =>
        Time.perf_begin()
        Time.perf_end()
      })
    end
    _collects("PosixDate", {() ? =>
      let date = PosixDate(86400)
      date.normal()
      if date.time() != 86400 then error end
      if date.format("%Y")? != "1970" then error end
    })

  fun _files() =>
    _FilesCase(_env)
    _collects("Path", {() ? =>
      if Path.cwd() == "" then error end
      if Path.abs(".") == "" then error end
      Path.canonical(".")?
    })

  fun _json() =>
    _collects("JSON float", {() ? =>
      match \exhaustive\ JSONParser.parse("[1.5, 2e3]")
      | let value: JSONValue =>
        if JSONPrinter.print(value) != "[1.5,2000.0]" then error end
      | let _: JSONParseError => error
      end
    })

  fun _others() =>
    let env = _env
    _collects("ActorPinning", {() =>
      let auth = PinUnpinActorAuth(env.root)
      ActorPinning.request_pin(auth)
      ActorPinning.request_unpin(auth)
      ActorPinning.is_successfully_pinned(auth)
    })
    _collects("Scheduler", {() =>
      let auth = SchedulerInfoAuth(env.root)
      Scheduler.schedulers(auth)
      Scheduler.active_schedulers(auth)
      Scheduler.minimum_schedulers(auth)
      Scheduler.will_yield_cpu(auth)
      Scheduler.scheduler_index(auth)
    })
    _collects("FILE", {() => @pony_os_stdout() })

  fun _refusals() =>
    _refuses("unlisted function", {() => @unlisted_function() })
    _refuses("usize", {() => "abc".cpointer().usize() })

  fun _collects(name: String, operation: _Operation) =>
    _Case(_env, name, operation, true)

  fun _refuses(name: String, operation: _Operation) =>
    _Case(_env, name, operation, false)

actor _Case
  embed _scratch: _Scratch = _Scratch

  new create(
    env: Env,
    name: String,
    operation: _Operation,
    collects: Bool)
  =>
    _run(env, name, operation, collects)

  be _run(env: Env, name: String, operation: _Operation, collects: Bool) =>
    try
      operation()?
    else
      _Failed(env, name + ": wrong result")
    end
    if _scratch.reuses_storage() != collects then
      _Failed(env, name + ": expected collection to be " + collects.string())
    end

actor _FilesCase
  """
  Uses files and directories, and then drops each File and Directory. They have
  finalizers that use `this` only to read primitive fields, so they don't stop
  collection.
  """
  embed _scratch: _Scratch = _Scratch
  var _collected_with_open_file: Bool = false

  new create(env: Env) =>
    _run(env)

  be _run(env: Env) =>
    try
      // This is in the directory of this test.
      let dir = FilePath.mkdtemp(FileAuth(env.root), "gc-in-behavior")?
      try
        _use_file(dir)?
        _use_directory(dir)?
      else
        _Failed(env, "files: wrong result")
      end
      if not dir.remove() then
        _Failed(env, "files: the temporary directory is still there")
      end
    else
      _Failed(env, "files: no temporary directory")
    end
    if not _collected_with_open_file then
      _Failed(env, "files: no collection with an open file")
    end
    if not _scratch.reuses_storage() then
      _Failed(env, "files: no collection")
    end

  fun ref _use_file(dir: FilePath) ? =>
    let path = dir.join("file")?
    let file = File(path)
    if not file.write("first\n") then error end
    file.print("second")
    file.queue("third\n".clone())
    // Only the file refers to the write that waits in it.
    _collected_with_open_file = _scratch.reuses_storage()
    if not file.flush() then error end
    file.sync()
    file.datasync()
    file.seek_start(0)
    if file.read_string(5) != "first" then error end
    if file.read(1).size() != 1 then error end
    if file.read_string(13) != "second\nthird\n" then error end
    if file.size() != 19 then error end
    if not file.set_length(6) then error end
    if file.errno() isnt FileOK then error end
    if not (file.chmod(FileMode) and file.touch()) then error end
    file.dispose()
    if not (path.touch() and path.chmod(FileMode)) then error end
    let info = FileInfo(path)?
    if info.size != 6 then error end
    // Windows has no owners, and can refuse to make a symbolic link.
    let owned = path.chown(info.uid, info.gid)
    let linked = path.symlink(dir.join("link")?)
    if linked then dir.join("link")?.remove() end
    ifdef not windows then if not (owned and linked) then error end end
    let read_only = OpenFile(path) as File
    if read_only.read_string(5) != "first" then error end
    read_only.dispose()
    if not path.rename(dir.join("renamed")?) then error end

  fun ref _use_directory(dir: FilePath) ? =>
    if not dir.join("made/inner")?.mkdir() then error end
    let directory = Directory(dir)?
    if directory.entries()?.size() != 2 then error end
    ifdef not windows then _use_relative(directory)? end
    directory.dispose()
    if not dir.join("made")?.remove() then error end

  fun ref _use_relative(directory: Directory) ? =>
    if not directory.mkdir("below") then error end
    let below: Directory = directory.open("below")?
    let new_file: File = directory.create_file("below/new")?
    new_file.print("text")
    new_file.dispose()
    let old_file: File = below.open_file("new")?
    if old_file.read_string(4) != "text" then error end
    old_file.dispose()
    let info = below.infoat("new")?
    if info.size != 5 then error end
    if
      not (below.chmodat("new", FileMode)
        and below.chownat("new", info.uid, info.gid)
        and below.touchat("new")
        and below.chmod(FileMode.>exec())
        and below.touch()
        and below.rename("new", directory, "moved")
        and directory.symlink(directory.path.join("moved")?, "link")
        and directory.remove("link")
        and directory.remove("moved"))
    then
      error
    end
    below.dispose()
    if not directory.remove("below") then error end

actor _PointerRoots
  """
  Keeps buffers alive only through raw pointers in a local, a field, an array, a
  tuple and an object, while the actor collects and fills the memory that it
  frees. Also holds pointers to memory that isn't in the actor's heap, which
  shows only that the collector can trace them.
  """
  let _env: Env
  embed _scratch: _Scratch = _Scratch
  var _field: Pointer[U8] tag = Pointer[U8]

  new create(env: Env, sent: Array[U8] val) =>
    _env = env
    _run(sent)

  be _run(sent: Array[U8] val) =>
    let expected = Array[Array[U8]]
    for value in Range[U8].till(0, 8) do
      expected.push(Array[U8].init(value, _Scratch.bytes()))
    end

    let local = _buffer(1)
    _field = _buffer(2)
    let in_array = [_buffer(3)]
    let in_tuple = (_buffer(4), USize(5))
    let inside = _inside(5)
    let in_object: (_PointerBox | None) = _PointerBox(_buffer(6))
    let from_another_actor = sent.cpointer()
    let literal = "literal".cpointer()
    let from_c = @pony_os_stdout()

    if not _scratch.reuses_storage() then
      _Failed(_env, "raw pointers: no collection")
    end

    try
      _check("local", local, expected(1)?)
      _check("field", _field, expected(2)?)
      _check("array", in_array(0)?, expected(3)?)
      _check("tuple", in_tuple._1, expected(4)?)
      _check("inside", inside, expected(5)?, _Scratch.bytes() / 2)
      _check("object", (in_object as _PointerBox).pointer, expected(6)?)
      _check("another actor's array", from_another_actor, expected(7)?)
    else
      _Failed(_env, "raw pointers: an array or an object changed")
    end
    if
      (@memcmp(literal, "LITERAL".lower().cpointer(), 7) != 0) or
      (from_c != @pony_os_stdout())
    then
      _Failed(_env, "raw pointers: a pointer outside of the heap changed")
    end

  fun _buffer(value: U8): Pointer[U8] tag =>
    Array[U8].init(value, _Scratch.bytes()).cpointer()

  fun _inside(value: U8): Pointer[U8] tag =>
    let buffer = Array[U8].init(value, _Scratch.bytes())
    try buffer.cpointer_at(_Scratch.bytes() / 2)? else Pointer[U8] end

  fun _check(
    name: String,
    pointer: Pointer[U8] tag,
    expected: Array[U8],
    size: USize = _Scratch.bytes())
  =>
    if @memcmp(pointer, expected.cpointer(), size) != 0 then
      _Failed(_env, "raw pointer in " + name + ": the buffer changed")
    end

class _PointerBox
  let pointer: Pointer[U8] tag

  new create(pointer': Pointer[U8] tag) =>
    pointer = pointer'

class _Scratch
  """
  Makes enough garbage that the actor has to collect, and returns whether it
  reused memory.
  """
  var _latest: Array[U8] = Array[U8]

  fun tag bytes(): USize => 65536

  fun ref reuses_storage(): Bool =>
    let addresses = Array[USize]
    var reused = false
    var i: USize = 0
    while i < 128 do
      _latest = Array[U8].init(0, bytes())
      let address = digestof _latest
      if addresses.contains(address) then reused = true end
      addresses.push(address)
      i = i + 1
    end
    reused

primitive _Failed
  fun apply(env: Env, message: String) =>
    env.err.print(message)
    @pony_exitcode(1)
