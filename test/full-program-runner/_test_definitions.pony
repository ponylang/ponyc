use "collections"
use "files"

primitive _StdinClose
  """
  Close the program's stdin as soon as it starts. What a test gets when it has
  neither a stdin.txt nor a stdin-after-stdout.txt.
  """

class val _StdinWrite
  """
  Write the contents of the test's stdin.txt to the program, then close its
  stdin. The contents can be empty: what a test with an empty stdin.txt asks for
  is a stdin that is closed with nothing in it.
  """
  let data: String val

  new val create(data': String val) =>
    data = data'

class val _StdinAfterStdout
  """
  Hold the program's stdin open, writing nothing to it, until the program prints
  the line in the test's stdin-after-stdout.txt; then write the contents of its
  stdin.txt, which are empty when it has none, and close stdin.

  This is how a test is given a stdin that is open with no input on it, which is
  what a program blocked on a read of stdin is waiting on. The program's own
  output ends the wait, so the test does not depend on how fast the machine is.
  A test fails if its program exits without printing the line.
  """
  let line: String val
  let data: String val

  new val create(line': String val, data': String val) =>
    line = line'
    data = data'

type _Stdin is (_StdinClose | _StdinWrite | _StdinAfterStdout)

class val _Runs
  """
  A test whose program compiles and runs: the exit code it must return, and
  the stdout it must print when the test has an `expected-stdout.txt`.
  """
  let exit_code: I32
  let stdout: (String val | None)

  new val create(exit_code': I32, stdout': (String val | None)) =>
    exit_code = exit_code'
    stdout = stdout'

type _Outcome is (_Runs | _ExpectedErrors)

class val _TestDefinition
  let name: String
  let path: String
  let stdin: _Stdin
  let program_args: Array[String] val
  let outcome: _Outcome

  new val create(
    name': String,
    path': String,
    stdin': _Stdin,
    program_args': Array[String] val,
    outcome': _Outcome)
  =>
    name = name'
    path = path'
    stdin = stdin'
    program_args = program_args'
    outcome = outcome'

class val _BrokenTest
  """
  A directory the runner could not turn into a test: it could not be opened or
  listed, or it has Pony sources but a configuration file could not be read.
  Unlike an entry that is not a test directory (None), the runner fails the run
  on one of these instead of dropping it.
  """
  let name: String
  let reason: String

  new val create(name': String, reason': String) =>
    name = name'
    reason = reason'

class _TestDefinitions
  let _verbose: Bool
  let _exclude: Set[String] val
  let _out: OutStream
  let _err: OutStream

  new create(
    verbose: Bool,
    exclude: Set[String] val,
    out: OutStream,
    err: OutStream)
  =>
    _verbose = verbose
    _exclude = exclude
    _out = out
    _err = err

  fun _str_pony_extension(): String => ".pony"
  fun _str_expected_exit_code(): String => "expected-exit-code.txt"
  fun _str_stdin(): String => "stdin.txt"
  fun _str_stdin_after_stdout(): String => "stdin-after-stdout.txt"
  fun _str_program_args(): String => "program-args.txt"
  fun _str_expected_stdout(): String => "expected-stdout.txt"

  fun _str_expected_compile_errors(): String =>
    "expected-compile-errors.txt"

  fun find(auth: FileAuth, path': String)
    : (Array[_TestDefinition] val | None)
  =>
    let path = if path'.size() > 0 then path' else "." end

    if _verbose then _out.print("Searching for tests in " + path) end

    let fp = FilePath(auth, path)
    if not fp.exists() then
      _err.print(_Colors.red() + path + ": path does not exist" +
        _Colors.none())
      return
    end

    let fi =
      try
        FileInfo(fp)?
      else
        _err.print(_Colors.red() + path + ": unable to get file info" +
          _Colors.none())
        return
      end

    if not fi.directory then
      _err.print(_Colors.red() + path + ": not a directory" + _Colors.none())
      return
    end

    let dir =
      try
        Directory(fp)?
      else
        _err.print(_Colors.red() + path + ": unable to open directory" +
          _Colors.none())
        return
      end

    let entries =
      try
        dir.entries()?
      else
        dir.dispose()
        _err.print(_Colors.red() + path + ": unable to get entries" +
          _Colors.none())
        return
      end

    let dir_path_str = dir.path.path
    dir.dispose()

    let definitions = recover iso Array[_TestDefinition] end
    let broken = Array[_BrokenTest]
    for entry in (consume entries).values() do
      if _exclude.contains(entry) then continue end

      match _get_definition(auth, dir_path_str, entry)
      | let def: _TestDefinition => definitions.push(def)
      | let bt: _BrokenTest => broken.push(bt)
      end
    end

    if broken.size() > 0 then
      _err.print(_Colors.red() + broken.size().string() +
        " test(s) could not be configured; failing the run:" + _Colors.none())
      for bt in broken.values() do
        _err.print(_Colors.red() + "  " + bt.name + ": " + bt.reason +
          _Colors.none())
      end
      return
    end

    let result: Array[_TestDefinition] val = consume definitions
    if _verbose then
      _out.print("Found " + result.size().string() + " test definitions.")
    end
    result

  fun _get_definition(
    auth: FileAuth,
    parent: String,
    child: String)
    : (_TestDefinition | _BrokenTest | None)
  =>
    let fp = FilePath(auth, Path.join(parent, child))

    // An entry that is not a directory is not a test; skip it. A directory the
    // runner cannot open or list is a broken test, not a skip.
    if not (try FileInfo(fp)?.directory else false end) then
      return None
    end

    let dir =
      try
        Directory(fp)?
      else
        return _BrokenTest(child, "unable to open directory")
      end

    let entries =
      try
        dir.entries()?
      else
        dir.dispose()
        return _BrokenTest(child, "unable to read directory entries")
      end

    let dir_path = dir.path.path
    let dir_fp = dir.path
    dir.dispose()

    var has_pony_sources = false
    var expected_exit_code = I32(0)
    var stdin_data: (String val | None) = None
    var stdin_after: (String val | None) = None
    var program_args = recover val Array[String] end
    var has_exit_code = false
    var expected_stdout: (String val | None) = None
    var expected_errors: (_ExpectedErrors | None) = None
    var config_error: (String | None) = None
    let ext_size = ISize.from[USize](_str_pony_extension().size())
    for entry in (consume entries).values() do
      let entry_lower = entry.lower()
      try
        let ext_pos = entry_lower.rfind(_str_pony_extension())?
        let ent_size = ISize.from[USize](entry_lower.size())
        if (ext_pos >= 0) and (ext_pos == (ent_size - ext_size)) then
          has_pony_sources = true
        end
      end

      if entry_lower == _str_expected_exit_code() then
        has_exit_code = true
        try
          let exit_code_fp = FilePath.from(dir_fp, entry)?
          match \exhaustive\ _get_expected_exit_code(exit_code_fp)
          | let code: I32 => expected_exit_code = code
          | let reason: String => config_error = reason
          end
        else
          config_error = "unable to read " + _str_expected_exit_code()
        end
      end

      if entry_lower == _str_stdin() then
        try
          stdin_data = _get_stdin(FilePath.from(dir_fp, entry)?)?
        else
          config_error = "unable to read " + _str_stdin()
        end
      end

      if entry_lower == _str_stdin_after_stdout() then
        try
          stdin_after = _get_stdin_after(FilePath.from(dir_fp, entry)?)?
        else
          config_error = "unable to read a line from " +
            _str_stdin_after_stdout()
        end
      end

      if entry_lower == _str_program_args() then
        try
          program_args = _get_program_args(FilePath.from(dir_fp, entry)?)?
        else
          config_error = "unable to read " + _str_program_args()
        end
      end

      if entry_lower == _str_expected_stdout() then
        try
          expected_stdout = _get_expected_stdout(FilePath.from(dir_fp, entry)?)?
        else
          config_error = "unable to read " + _str_expected_stdout()
        end
      end

      if entry_lower == _str_expected_compile_errors() then
        try
          match \exhaustive\ _CompileErrors.parse_expected(
            _read_all(FilePath.from(dir_fp, entry)?)?)
          | let e: _ExpectedErrors => expected_errors = e
          | let reason: String => config_error = reason
          end
        else
          config_error = "unable to read " + _str_expected_compile_errors()
        end
      end
    end

    let outcome: _Outcome =
      match \exhaustive\ expected_errors
      | let e: _ExpectedErrors =>
        if expected_stdout isnt None then
          config_error = "a test can't have both " + _str_expected_stdout() +
            " and " + _str_expected_compile_errors()
        elseif has_exit_code then
          config_error = "a test can't have both " +
            _str_expected_exit_code() + " and " +
            _str_expected_compile_errors()
        end
        e
      | None => _Runs(expected_exit_code, expected_stdout)
      end

    let stdin: _Stdin =
      match (stdin_after, stdin_data)
      | (let l: String val, let d: String val) => _StdinAfterStdout(l, d)
      | (let l: String val, None) => _StdinAfterStdout(l, "")
      | (None, let d: String val) => _StdinWrite(d)
      else
        _StdinClose
      end

    if not has_pony_sources then
      None
    else
      match \exhaustive\ config_error
      | let reason: String => _BrokenTest(child, reason)
      | None =>
        _TestDefinition(child, dir_path, stdin, program_args, outcome)
      end
    end

  fun _get_stdin(fp: FilePath): String val ? =>
    """
    The contents of a test's stdin.txt.
    """
    _read_all(fp)?

  fun _read_all(fp: FilePath): String val ? =>
    """
    The contents of the file at `fp`. The file is closed before returning, so
    reading every test's files doesn't hold a descriptor open per file until
    the garbage collector gets to it.
    """
    match OpenFile(fp)
    | let f: File =>
      let text = f.read_string(f.size())
      f.dispose()
      text
    else
      error
    end

  fun _first_line(text: String val): String val ? =>
    """
    The first line of `text`, without its line end; an error if `text` is
    empty.
    """
    if text.size() == 0 then error end
    _LineEnds.normalize(text).split_by("\n")(0)?

  fun _get_expected_stdout(fp: FilePath): String val ? =>
    """
    The contents of a test's expected-stdout.txt with its line ends read as LF
    (`_LineEnds.normalize`), so a file checked out with either line end gives
    the same text.
    """
    _LineEnds.normalize(_read_all(fp)?)

  fun _get_stdin_after(fp: FilePath): String val ? =>
    """
    The line in a test's stdin-after-stdout.txt, without its line end; an error
    if the file doesn't have exactly one line or if the line is empty.
    """
    let text = _LineEnds.normalize(_read_all(fp)?)
    let line: String val =
      if text.at("\n", -1) then text.trim(0, text.size() - 1) else text end
    if (line.size() == 0) or line.contains("\n") then error end
    line

  fun _get_program_args(fp: FilePath): Array[String] val ? =>
    let lines: Array[String] val = _read_all(fp)?.split_by("\n")
    recover val
      let args = Array[String]
      for line in lines.values() do
        let arg = line.clone() .> strip()
        if arg.size() > 0 then
          args.push(consume arg)
        end
      end
      args
    end

  fun _get_expected_exit_code(fp: FilePath): (I32 | String) =>
    """
    The expected exit code from a test's expected-exit-code.txt, or a reason it
    could not be read. The reason is returned rather than printed so that a
    directory that turns out not to be a test stays quiet.
    """
    let text =
      try
        _read_all(fp)?
      else
        return "unable to read " + _str_expected_exit_code()
      end
    let line =
      try
        _first_line(text)?
      else
        return _str_expected_exit_code() + " is empty"
      end
    try
      line.i32()?
    else
      "unable to parse expected exit code: '" + line + "'"
    end
