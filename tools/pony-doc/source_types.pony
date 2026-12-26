class val DocSourceFile
  """
  A source file included in the documentation output.
  """
  let module_name: String
  // The same as DocSourceLocation.file_path for everything in the file.
  let file_path: String
  let filename: String
  let content: String

  new val create(
    module_name': String,
    file_path': String,
    filename': String,
    content': String)
  =>
    module_name = module_name'
    file_path = file_path'
    filename = filename'
    content = content'

class val DocSourceLocation
  """
  The source location of a documented element.
  """
  let file_path: String
  let line: USize

  new val create(file_path': String, line': USize) =>
    file_path = file_path'
    line = line'
