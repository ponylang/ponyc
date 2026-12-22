use ".."
use ws = "../workspace"
use "files"
use "json"
use "pony_compiler"
use "pony_test"

primitive \nodoc\ _IgnoredDocumentsTests is TestList
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    for uri in
      [ "corral.json"; "README.md"; ".hidden.pony"
        "untitled:Untitled-1.pony"
        "git:/p/a.pony?%7B%22ref%22%3A%22~%22%7D"
        "diff:///p/a.pony"
        "file://server/p/a.pony" ].values()
    do
      test(WsTest(_IgnoredDocumentTest(uri)))
    end
    test(WsTest(_PonyDocumentTest))

class \nodoc\ iso _IgnoredDocumentTest is WsUnitTest
  """
  Opening, saving and closing a document that isn't a Pony file on this machine
  has no effect. A name without a scheme is a file in the workspace.
  """
  let _document: String

  new iso create(document: String) =>
    _document = document

  fun name(): String => "ignored_documents/" + _document

  fun setup_workspace(builder: WorkspaceBuilder) =>
    None

  fun apply(dir: FilePath, h: TestHelper) =>
    h.long_test(20_000_000_000)
    let uri: String =
      if _document.contains(":") then
        _document
      else
        _ClientSpelling.uri(dir.path + "/" + _document)
      end
    _DocumentClient(h, ws.WorkspaceFolders(FileAuth(h.env.root), [dir.path]))
      .> expect(
        ["ignoring did_open"; "ignoring did_save"; "ignoring did_close"])
      .> send_document(uri)

class \nodoc\ iso _PonyDocumentTest is WsUnitTest
  """
  A Pony file is compiled when it is opened and saved, also if it isn't on the
  disk yet.
  """
  fun name(): String => "ignored_documents/pony_file"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    None

  fun apply(dir: FilePath, h: TestHelper) =>
    h.long_test(20_000_000_000)
    let publications = "textDocument/publishDiagnostics"
    _DocumentClient(h, ws.WorkspaceFolders(FileAuth(h.env.root), [dir.path]))
      .> expect(
        [ "compile"; publications; "window/showMessage"
          "compile"; publications; "window/showMessage" ])
      .> send_document(_ClientSpelling.uri(dir.path + "/new.pony"))

actor \nodoc\ _DocumentClient is (Channel & RequestSender & LspCompiler)
  """
  Opens, saves and closes a document, and checks what the server does. Each
  compilation has an error.
  """
  let _h: TestHelper
  let _manager: ws.WorkspaceManager
  let _seen: Array[String] = Array[String]
  var _expected: Array[String] val = []
  var _uri: String = ""
  var _step: USize = 0
  var _round_trips_left: USize = 0
  var _run: USize = 0

  new create(h: TestHelper, folders: ws.WorkspaceFolders) =>
    _h = h
    let document =
      JSONObject.update("publishDiagnostics", JSONObject)
    let capabilities = JSONObject.update("textDocument", document)
    _manager =
      ws.WorkspaceManager(
        folders,
        FileAuth(h.env.root),
        this,
        this,
        Client.from(JSONObject.update("capabilities", capabilities)),
        this)

  be expect(expected: Array[String] val) =>
    _expected = expected

  be send_document(uri: String) =>
    _uri = uri
    _next()

  fun ref _next() =>
    _step = _step + 1
    let notification = Notification("textDocument/did", None)
    match _step
    | 1 => _manager.did_open(_uri, notification)
    | 2 => _manager.did_save(_uri, notification)
    | 3 => _manager.did_close(_uri, notification)
    | 4 =>
      _h.assert_array_eq_unordered[String](_expected, _seen)
      _h.complete(true)
      return
    end
    _barrier(2)

  be _barrier(round_trips: USize) =>
    """
    Wait until the manager has handled the notification and the result of the
    compilation that it started.
    """
    if round_trips == 0 then
      _next()
    else
      _round_trips_left = round_trips
      _manager.workspace_symbol(
        "", RequestMessage(I64(0), Methods.workspace().symbol(), None))
    end

  be send(msg: Message val) =>
    match msg
    | let notification: Notification => _seen.push(notification.method)
    | let response: ResponseMessage => _barrier(_round_trips_left - 1)
    end

  be log(data: String, message_type: MessageType = Debug) =>
    if data.at("ignoring did_") then
      try _seen.push(data.substring(0, data.find(" of ")?)) end
    end

  be compile(
    package: FilePath,
    paths: Array[FilePath] val,
    notify: CompilerNotify tag)
  =>
    _seen.push("compile")
    _run = _run + 1
    notify.done_compiling(package, [Error.message("an error")], _run)

  be apply_settings(settings: (Settings | None)) => None
  be set_notifier(notifier: Notifier tag) => None
  be dispose() => None

  be send_request(
    method: String,
    params: (JSONObject | JSONArray | None),
    notify: (ResponseNotify | None) = None)
  =>
    None
