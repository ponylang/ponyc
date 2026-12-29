use "collections"
use "files"
use "pony_compiler"

class ref ProgramErrors
  """
  The errors of each program whose last compilation failed, by the directory of
  the program.

  Several programs can report errors in the same file. They aren't always the
  same, because a program can use a type in a way that is an error in the file
  of that type.
  """
  let _reports: Map[String, _ErrorReport] = Map[String, _ErrorReport]

  fun ref succeeded(
    program_dir: String,
    package_dirs: Array[String] box)
    : Array[String]
  =>
    """
    Remove the program in `program_dir` and the programs in `package_dirs`,
    which are its packages. Remove all errors in files of those packages.

    Return the other programs that had errors there. Those errors can still
    exist, so the caller must compile these programs again.
    """
    try _reports.remove(program_dir)? end
    for dir in package_dirs.values() do
      try _reports.remove(dir)? end
    end
    let changed = Array[String]
    for (program, report) in _reports.pairs() do
      if report.remove_packages(package_dirs) then changed.push(program) end
    end
    changed

  fun ref failed(
    program_dir: String,
    file_errors: Array[(String, Error)] box,
    message': String)
  =>
    """
    Replace the errors of the program in `program_dir`. `file_errors` has those
    in a file, with the path of the file. `message'` has the others.
    """
    _reports(program_dir) = _ErrorReport(file_errors, message')

  fun contains(program_dir: String): Bool =>
    """
    Return whether the last compilation of the program failed.
    """
    _reports.contains(program_dir)

  fun ref remove(program_dir: String): Array[String] =>
    """
    Remove the program in `program_dir`. Return the directory of each package
    that it had errors in.
    """
    let dirs = Array[String]
    try
      for (file, _) in _reports.remove(program_dir)?._2.file_errors.values() do
        let dir = Path.dir(file)
        if not dirs.contains(dir, {(a, b) => a == b }) then dirs.push(dir) end
      end
    end
    dirs

  fun ref remove_missing(auth: FileAuth): Array[String] =>
    """
    Remove the errors of each program whose directory doesn't exist anymore.
    Nothing compiles it again, so its errors would never go away.
    Return the directories of these programs.
    """
    let missing = Array[String]
    for dir in _reports.keys() do
      if not FilePath(auth, dir).exists() then missing.push(dir) end
    end
    for dir in missing.values() do
      try _reports.remove(dir)? end
    end
    missing

  fun failed_programs(): Iterator[String]^ =>
    """
    Return the directory of each program in here.
    """
    _reports.keys()

  fun message(program_dir: String): String =>
    """
    Return the errors of a program that aren't in a file, or an empty string.
    """
    try _reports(program_dir)?.message else "" end

  fun errors(): Array[Error] =>
    """
    Return the errors in files. An error that several programs reported is in
    the result more than once.
    """
    let all = Array[Error]
    for report in _reports.values() do
      for (_, err) in report.file_errors.values() do all.push(err) end
    end
    all

class ref _ErrorReport
  var file_errors: Array[(String, Error)] box
  let message: String

  new ref create(file_errors': Array[(String, Error)] box, message': String) =>
    file_errors = file_errors'
    message = message'

  fun ref remove_packages(dirs: Array[String] box): Bool =>
    """
    Remove the errors in files of the packages in `dirs`. Return whether there
    were any.
    """
    let kept = Array[(String, Error)]
    for (file, err) in file_errors.values() do
      if not dirs.contains(Path.dir(file), {(a, b) => a == b }) then
        kept.push((file, err))
      end
    end
    let is_changed = kept.size() < file_errors.size()
    file_errors = kept
    is_changed
