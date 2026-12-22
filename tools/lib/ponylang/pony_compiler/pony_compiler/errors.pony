use @errors_get_first[NullablePointer[_ErrorMsg] val](
  errors: Pointer[_Errors] tag)

class val Error
  """
  A compilation error with source location and message.
  """
  let file: (String val | None)
    """
    Absolute path to the file containing this error.

    Is `None` for errors without file context.
    """
  let position: Position
  let msg: String
    """
    Error Message.
    """
  let infos: Array[Error] val
    """
    Additional informational messages, possibly with a
    file context. These have no `infos` of their own.
    """
  let source_snippet: (String val | None)
    """
    Used for displaying the error message in the context
    of the source.

    Is `None` for errors without file context.
    """

  new val create(msg': _ErrorMsg val) =>
    """
    Copy out all the error information, so the ErrorMsg
    can be deleted afterwards.
    """
    file = _copy(msg'.file)
    position = Position(msg'.line, msg'.pos)
    msg = recover val String.copy_cstring(msg'.msg) end
    source_snippet = _copy(msg'.source)

    var frame_ptr = msg'.frame
    let infos_arr =
      recover trn Array[Error].create(0) end
    while not frame_ptr.is_none() do
      try
        let frame: _ErrorMsg val = frame_ptr()?
        infos_arr.push(Error._info(frame))
        frame_ptr = frame.frame
      end
    end
    infos = consume infos_arr

  new val _info(msg': _ErrorMsg val) =>
    """
    Copy out an informational message of an error. Its `frame` is the next
    message of that error, not a detail of this one, so `infos` is empty.
    """
    file = _copy(msg'.file)
    position = Position(msg'.line, msg'.pos)
    msg = recover val String.copy_cstring(msg'.msg) end
    source_snippet = _copy(msg'.source)
    infos = []

  new val message(message': String val) =>
    """
    Create an error without file context, containing
    only the given `message`.
    """
    file = None
    position = Position.min()
    msg = message'
    source_snippet = None
    infos = Array[Error].create(0)

  fun tag _copy(ptr: Pointer[U8] val): (String val | None) =>
    if ptr.is_null() then
      None
    else
      recover val String.copy_cstring(ptr) end
    end

  fun has_file_context(): Bool =>
    (file isnt None) and (position > Position.min())

// Copies the layout of errormsg_t (src/libponyc/ast/error.h) field for field.
// If the two differ, the Pony tools read the wrong fields of each error.
struct val _ErrorMsg
  var file: Pointer[U8] val =
    recover val file.create() end
  var line: USize = 0
  var pos: USize = 0
  var msg: Pointer[U8] val =
    recover val msg.create() end
  var source: Pointer[U8] val =
    recover val source.create() end
  var frame: NullablePointer[_ErrorMsg] val = frame.none()
  var next: NullablePointer[_ErrorMsg] val = next.none()
  var in_copy: Bool = false

primitive _Errors
  """
  Opaque handle to libponyc's errors_t.
  """
  fun extract(errors: Pointer[_Errors] tag): Array[Error] val ? =>
    """
    Copy out every error in `errors`. Raises an error if `errors` is null.
    """
    if errors.is_null() then error end
    let errs = recover trn Array[Error] end
    var msg_ptr: NullablePointer[_ErrorMsg] val = @errors_get_first(errors)
    while not msg_ptr.is_none() do
      try
        let msg: _ErrorMsg val = msg_ptr()?
        errs.push(Error.create(msg))
        msg_ptr = msg.next
      end
    end
    consume errs
