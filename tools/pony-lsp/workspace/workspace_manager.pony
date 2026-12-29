use ".."
use "collections"
use pc = "collections/persistent"
use "files"
use "itertools"

use "pony_compiler"
use "json"

actor WorkspaceManager
  """
  Handling all operations on a workspace.

  A workspace is initially created by scanning its directory
  and extracting information from available `corral.json` files.

  More information is obtained during execution of the type-checking
  pipeline of the libponyc compiler. After first successful compilation
  we should have all information at hand to do LSP work.
  """

  var _folders: WorkspaceFolders
  let _paths: ClientPaths = ClientPaths
  let _published: PublishedDiagnostics = PublishedDiagnostics
  let _file_auth: FileAuth
  let _client: Client
  let _channel: Channel
  let _request_sender: RequestSender
  let _compiler: LspCompiler
  let _modules: Map[String, ModuleState]
  var _compile_run: USize = 0
  var _compilations: USize = 0
    """
    How many compilations were started.
    """
  let _queue: CompileQueue = CompileQueue
  var _refresh_tokens: Bool = false
  var _document_requests: Array[(String, RequestMessage val)] =
    Array[(String, RequestMessage val)]
    """
    Requests for document symbols or semantic tokens that await compilation.
    """
  let _errors: ProgramErrors = ProgramErrors

  new create(
    file_auth': FileAuth,
    channel': Channel,
    request_sender': RequestSender,
    client': Client,
    compiler': LspCompiler)
  =>
    _file_auth = file_auth'
    _folders = WorkspaceFolders(file_auth', [])
    _client = client'
    _channel = channel'
    _request_sender = request_sender'
    _compiler = compiler'
    _modules = _modules.create()

  fun ref _ensure_module(module_path: FilePath): ModuleState =>
    try
      this._modules(module_path.path)?
    else
      this._modules.insert(
        module_path.path,
        ModuleState.create(
          ModuleDataBuilder.from_path(module_path), this._channel)
        )
    end

  fun ref _publish_diagnostics(document_path: String, diagnostics: JSONArray) =>
    """
    Publish the diagnostics of a document to each URI it is open under. If it
    isn't open, publish them to the URI that `ClientPaths` has for it. Clears
    earlier diagnostics at other URIs.
    """
    let uris = this._paths.all_uris(document_path)
    let shown: Array[String] val =
      if diagnostics.size() > 0 then uris else [] end
    for uri in this._published.update(document_path, shown).values() do
      if not uris.contains(uri, {(a, b) => a == b }) then
        this._send_diagnostics(uri, JSONArray)
      end
    end
    for uri in uris.values() do
      this._send_diagnostics(uri, diagnostics)
    end

  fun ref _update_client_diagnostics() =>
    """
    Publish the diagnostics of all documents. If the client doesn't support
    that, ask it to request them again.
    """
    if this._client.supports_publish_diagnostics() then
      this._publish_all_diagnostics()
    elseif this._client.supports_workspace_diagnostic_refresh() then
      this._request_sender.send_request(
        Methods.workspace().diagnostic().refresh(), None)
    end

  fun ref _publish_all_diagnostics() =>
    """
    Publish the diagnostics of each document that has some, that still shows
    earlier ones, or that the server knows.
    """
    let by_document = this._diagnostics_by_document()
    for mod in this._modules.values() do
      for path in mod.document_paths() do
        by_document.insert_if_absent(path, pc.Vec[JSONValue])
      end
    end
    for path in this._published.paths() do
      by_document.insert_if_absent(path, pc.Vec[JSONValue])
    end
    for (path, diagnostics) in by_document.pairs() do
      this._publish_diagnostics(path, JSONArray(diagnostics))
    end

  fun _diagnostics_by_document(): Map[String, pc.Vec[JSONValue]] =>
    """
    Return the diagnostics from the errors of all programs, by the compiler's
    path of the document they are in.
    """
    let by_document = Map[String, pc.Vec[JSONValue]]
    // Programs that use the same package can report the same error in it.
    let seen = Set[String]
    for err in this._errors.errors().values() do
      match CompilerDiagnostic(err, this._paths)
      | let root: Diagnostic =>
        let key: String =
          root.file_uri() + JSONPrinter.print(root.to_json())
        if seen.contains(key) then continue end
        seen.set(key)
        for diagnostic in root.expand_related().values() do
          by_document.upsert(
            this._paths.from_uri(diagnostic.file_uri()),
            pc.Vec[JSONValue].push(diagnostic.to_json()),
            {(current: pc.Vec[JSONValue], provided: pc.Vec[JSONValue]) =>
              current.concat(provided.values())
            })
        end
      end
    end
    by_document

  fun ref _send_diagnostics(uri: String, diagnostics: JSONArray) =>
    this._channel.send(
      Notification.create(
        Methods.text_document().publish_diagnostics(),
        JSONObject
          .update("uri", uri)
          .update("diagnostics", diagnostics)))

  fun _get_module(module_path: FilePath): (this->ModuleState | None) =>
    try
      this._modules(module_path.path)?
    else
      None
    end

  be set_folders(
    folders: WorkspaceFolders,
    modules: Array[ModuleData val] val)
  =>
    """
    Replace the workspace folders. `modules` has the modules that a scan found
    in each of them.
    """
    let old_folders = this._folders = folders
    this._paths.clear_folders()
    for folder in folders.folders.values() do
      this._paths.add_folder(folder.path.path, folder.client_path)
    end

    let found = Map[String, ModuleData]
    for data in modules.values() do
      let path = data.folder.path
      found(path) = try found(path)?.combine(data) else data end
    end

    let is_first = this._modules.size() == 0
    _remove_missing_program_errors()
    for (path, state) in this._modules.pairs() do
      if (not folders.contains(path)) and
        (state.is_folder_removed or old_folders.contains(path))
      then
        // What is known about it stays, for documents that are still open.
        state.set_folder_removed()
        this._drop_if_removed(path, state)
        continue
      end
      let data =
        try
          found(path)?
        else
          ModuleDataBuilder.from_path(state.data.folder)
        end
      let has_new_dependencies = not data.has_same_dependencies(state.data)
      state.set_data(data)
      if has_new_dependencies then this._outdate(path, state) end
    end
    for (path, data) in found.pairs() do
      if not this._modules.contains(path) then
        this._modules(path) = ModuleState.create(data, this._channel)
      end
    end

    if not is_first then this._update_client_diagnostics() end
    this._compile_next()

  be settings_changed() =>
    """
    Handle new settings of the compiler.
    """
    for (path, state) in this._modules.pairs() do
      if state.is_folder_removed and (not this._has_open_document(state)) then
        state.set_outdated(this._compilations)
      else
        this._outdate(path, state)
      end
    end
    this._compile_next()

  fun ref _outdate(path: String, state: ModuleState) =>
    """
    Handle a change of something that the module in the directory `path` depends
    on. Compile it again if it has an open document, if its last compilation
    failed, or if it is being compiled. If not, compile it when one of its
    documents is opened.
    """
    if this._has_open_document(state) or this._errors.contains(path) or
      this._queue.is_compiling(path)
    then
      this._queue.outdated(path)
    else
      state.set_outdated(this._compilations)
    end

  fun ref _remove_missing_program_errors() =>
    // Without the error report, an earlier compilation can look current.
    for dir in _errors.remove_missing(_file_auth).values() do
      try _modules(dir)?.set_outdated(_compilations) end
    end

  fun ref _drop_if_removed(path: String, state: ModuleState) =>
    """
    Remove the errors of the program in the directory `path`, if the client
    removed its workspace folder and has none of its documents open.
    """
    if state.is_folder_removed and (not this._has_open_document(state)) then
      for dir in this._errors.remove(path).values() do
        // The program can have reported errors in a package with an open
        // document. They are gone now, but can still exist.
        try
          if this._has_open_document(this._modules(dir)?) then
            this._queue.outdated(dir)
          end
        end
      end
      this._queue.remove(path, this._errors.failed_programs())
      // Its errors are gone, so it needs a new result if the client adds the
      // folder again. The old result stays, because others can use it.
      state.set_outdated(this._compilations)
    end

  fun _has_open_document(state: ModuleState box): Bool =>
    for path in state.document_paths() do
      if this._paths.is_open(path) then return true end
    end
    false

  fun box _find_workspace_module(document_path: String): this->ModuleState ? =>
    """
    Try to find the module in the workspace from the
    given `document_path` by iterating up the directory
    tree to see if any dir belongs to one of the
    modules of the workspace.

    Errors if no module could be found.
    """
    var dir_path = Path.dir(document_path)
    while (dir_path != ".") do
      try
        let mod = this._modules(dir_path)?
        return mod
      end
      let parent = Path.dir(dir_path)
      if parent == dir_path then
        break // hit filesystem root
      end
      dir_path = parent
    end
    error

  be done_compiling(
    program_dir: FilePath,
    result: (Program val | Array[Error val] val),
    run: USize)
  =>
    """
    Handle compilation completion.
    """
    if this._client.supports_window_work_done_progress()
    then
      let message =
        match \exhaustive\ result
        | let p: Program val => "Success"
        | let errors: Array[Error val] val => errors.size().string() + " Errors"
        end
      this._channel.send(
        Notification(
          Methods.progress(),
          JSONObject
            .update(
              "token",
              this._compilation_token(program_dir))
            .update(
              "value",
              JSONObject
                .update("kind", "end")
                .update("message", message)
            )
        )
      )
    end
    let reason = this._queue.finished()
    this._channel.log(
      "done compilation run " + run.string() +
      " of " + program_dir.path)

    if reason is _Dropped then
      this._compile_run = run
      this._channel.log("Ignoring the result for " + program_dir.path)
    // ignore older compile runs
    elseif run > this._compile_run then
      this._compile_run = run
      match \exhaustive\ result
      | let program: Program val =>
        this._channel.log("Successfully compiled " + program_dir.path)
        // create/update module states for every
        // module being part of the program
        let packages = Array[Module val]
        let package_dirs = Array[String]
        for mod in program.modules() do
          packages.push(mod)
          package_dirs.push(mod.path)
          let module_path = FilePath(this._file_auth, mod.path)
          this._ensure_module(module_path)
            .> update(mod, run)
            .> set_compiled(this._compilations)
        end
        let changed = this._errors.succeeded(program_dir.path, package_dirs)
        this._queue.succeeded(
          packages, this._errors.failed_programs(), changed)
      | let errors: Array[Error val] val =>
        this._channel.log(
          "Compilation failed with " + errors.size().string() + " errors")

        let file_errors = Array[(String, Error)]
        let fileless_messages = recover trn String end
        for err in errors.values() do
          match \exhaustive\ CompilerDiagnostic(err, this._paths)
          | let root: Diagnostic =>
            file_errors.push((this._paths.from_uri(root.file_uri()), err))
            for diagnostic in root.expand_related().values() do
              this._channel.log(
                "ERROR: " + diagnostic.message +
                " in file " + diagnostic.file_uri())
              let err_file = this._paths.from_uri(diagnostic.file_uri())
              let err_module_path =
                FilePath(this._file_auth, Path.dir(err_file))
              let module_state = this._ensure_module(err_module_path)
              let document_state = module_state.ensure_document(err_file)
              document_state.add_diagnostic(run, diagnostic)
            end
          | None =>
            fileless_messages .> append("\n") .> append(err.msg)
            for info in err.infos.values() do
              fileless_messages.append("\n")
              match info.file
              | let file: String if file.size() > 0 =>
                fileless_messages
                  .> append(this._paths.to_client(file))
                  .> append(":")
                  .> append(info.position.string())
                  .> append(": ")
              end
              fileless_messages.append(info.msg)
            end
          end
        end
        let message: String = consume fileless_messages
        // The user didn't start an automatic compilation, so its message is
        // only shown if it is a new one.
        let is_shown =
          (reason is _Automatic) and
            (this._errors.message(program_dir.path) == message)
        this._errors.failed(program_dir.path, file_errors, message)
        this._queue.failed(program_dir.path, this._errors.failed_programs())
        if (message.size() > 0) and (not is_shown) then
          this._channel.send(
            Notification(
              Methods.window().show_message(),
              JSONObject
                .update("type", I64(1))
                .update(
                  "message",
                  this._paths.to_client(program_dir.path) + ":" +
                    message)))
        end
      end

      _remove_missing_program_errors()
      this._update_client_diagnostics()
      _refresh_tokens = _client.semantic_tokens.refresh
      if this._client.supports_inlay_hint_refresh() then
        // tell the client to re-request inlay hints for all open documents
        this._request_sender.send_request(
          Methods.workspace().inlay_hint().refresh(), None)
      end
      if this._client.supports_folding_range_refresh() then
        // tell the client to re-request folding ranges for all open documents
        this._request_sender.send_request(
          Methods.workspace().folding_range().refresh(), None)
      end
    else
      this._channel.log(
        "Received compilation result for run " + run.string() +
        " but already received results for run " + this._compile_run.string())
    end

    // One refresh covers all the packages in the queue.
    if (not _compile_next()) and _refresh_tokens then
      _refresh_tokens = false
      _request_sender.send_request(
        Methods.workspace().semantic_tokens_refresh(), None)
    end
    this._answer_document_requests()

  fun ref _compile_next(): Bool =>
    """
    Return true if we started another compilation.
    """
    match this._queue.start_next(this._file_auth)
    | let dir: String =>
      this._compile(this._ensure_module(FilePath(this._file_auth, dir)))
      true
    else
      false
    end

  fun ref _answer_document_requests() =>
    """
    Retry waiting requests. Some can still need another compilation.
    """
    if _document_requests.size() == 0 then return end
    let tokens = Map[String, (JSONObject | None)]
    let requests =
      this._document_requests = Array[(String, RequestMessage val)]
    let pending = if requests.size() > 1 then _queue.expected() end
    for (path, request) in requests.values() do
      if request.method == Methods.text_document().semantic_tokens_full() then
        _handle_semantic_tokens(path, request, tokens, pending)
      else
        this._handle_document_symbols(path, request, pending)
      end
    end

  fun ref _compile(module: ModuleState) =>
    """
    Notify the client and compile. `module` must be the package that
    `CompileQueue.start_next` returned, because the queue keeps track of the
    running compilation.
    """
    this._channel.log("Compiling module " + module.data.string())
    this._compilations = this._compilations + 1
    module.set_compiled(this._compilations)

    let token = this._compilation_token(module.data.folder)
    if this._client.supports_window_work_done_progress()
    then
      let chan = this._channel
      let progress_begin_notification =
        Notification(
          Methods.progress(),
          JSONObject
            .update("token", token)
            .update(
              "value",
              JSONObject
                .update("kind", "begin")
                .update(
                  "title",
                  "Compiling " +
                  Path.base(this._paths.to_client(module.data.folder.path)) +
                  " (" + this._compile_run.string() + ")")
                .update("cancellable", false)
            )
        )
      this._request_sender.send_request(
        Methods.window().work_done_progress().create(),
        JSONObject.update("token", token),
        object is ResponseNotify
          let _chan: Channel = chan
          be notify(method: String val, r: ResponseMessage val) =>
            if r.is_result() then
              _chan.send(progress_begin_notification)
            end
        end
      )
    end
    _compiler.compile(module.data.folder, module.data.dependencies, this)

  fun _compilation_token(module: FilePath): String =>
    recover val
      String.create(128)
        .> append("pony-lsp")
        .> append(module.path)
        .> append("/compile/")
        .> append(this._compile_run.string())
    end

  be did_open(document_uri: String, notification: Notification val) =>
    """
    Handling the textDocument/didOpen notification.
    """
    if not Uris.is_pony_file(document_uri) then
      this._channel.log(
        "ignoring did_open of " + document_uri + ": not a Pony file")
      return
    end
    let document_path = this._paths.open(document_uri)
    this._channel.log("handling did_open of " + document_path)

    let module_path = FilePath(this._file_auth, Path.dir(document_path))
    let module_state: ModuleState = this._ensure_module(module_path)
    this._channel.log(
      "did_open in pony module @ " + module_state.data.folder.path)
    let doc_state = module_state.ensure_document(document_path)
    if doc_state.needs_compilation() or module_state.is_outdated() then
      this._queue.opened(document_path)
      this._compile_next()
    else
      // Opening this document starts no compilation, so publish its known
      // errors to the new URI here.
      if this._client.supports_publish_diagnostics() then
        try
          let diagnostics = this._diagnostics_by_document()(document_path)?
          this._publish_diagnostics(document_path, JSONArray(diagnostics))
        end
      end
    end

  be did_close(document_uri: String, notification: Notification val) =>
    """
    Handling the textDocument/didClose notification.
    """
    if not Uris.is_pony_file(document_uri) then
      this._channel.log(
        "ignoring did_close of " + document_uri + ": not a Pony file")
      return
    end
    let document_path = this._paths.close(document_uri)
    this._channel.log("handling did_close of " + document_path)

    if not this._paths.is_open(document_path) then
      match this._get_module(
        FilePath(this._file_auth, Path.dir(document_path)))
      | let module_state: ModuleState =>
        try module_state.remove_document(document_path)? end
        if module_state.is_folder_removed then
          this._drop_if_removed(Path.dir(document_path), module_state)
          this._update_client_diagnostics()
        end
      end
      this._queue.closed(document_path)
      this._compile_next()
    end

  be did_save(document_uri: String, notification: Notification val) =>
    """
    Handling the textDocument/didSave notification.
    """
    if not Uris.is_pony_file(document_uri) then
      this._channel.log(
        "ignoring did_save of " + document_uri + ": not a Pony file")
      return
    end
    let document_path = this._paths.from_uri(document_uri)
    this._channel.log("handling did_save of " + document_path)
    let text_hash =
      try
        (JSONPathParser.compile("$.text")?
          .query_one(notification.params) as String).hash()
      end
    this._queue.saved(document_path, text_hash)
    this._compile_next()

  be hover(document_uri: String, request: RequestMessage val) =>
    """
    Handling the textDocument/hover request.
    """
    // Parse position from request params
    (let line, let column) =
      match \exhaustive\ _parse_position(request)
      | (let l: I64, let c: I64) => (l, c)
      | None => return // Error already sent
      end

    let document_path = this._paths.from_uri(document_uri)

    // Find AST node at the position
    match \exhaustive\ _find_node_and_file(document_path, line, column)
    | (let hover_node: AST box, _, let cursor: Position) =>
      this._channel.log("Found AST node: " + hover_node.debug())

      if
        _is_on_keyword(hover_node, cursor) or _is_after_name(hover_node, cursor)
      then
        this._channel.send(ResponseMessage.create(request.id, None))
        return
      end

      // Extract hover information and build response
      match \exhaustive\ HoverFormatter.create_hover(hover_node)
      | let hover_text: String =>
        // Use the original hover node for highlighting,
        // not any definition it may reference
        let hover_response = _build_hover_response(hover_text, hover_node)
        this._channel.send(ResponseMessage( request.id, hover_response))
        return
      | None =>
        this._channel.log(
          "No hover info available for node type: " +
          TokenIds.string(hover_node.id()))
      end
    | None =>
      this._channel.log("No hover data found for position")
    end

    // Send null response on failure
    this._channel.send(ResponseMessage.create(request.id, None))

  fun _is_on_keyword(node: AST box, cursor: Position): Bool =>
    """
    Return whether `cursor` is on the keyword that `node` starts with (`fun`,
    `be`, `new`, `let`, `var` or `embed`), or on one of its capabilities. There
    is no hover on those, but the index finds `node` there.

    The compiler can add such a token, for example the default capability of a
    type. Then there is none in the source, and this returns `false`.
    """
    let keyword =
      match node.id()
      | TokenIds.tk_fun() => "fun"
      | TokenIds.tk_be() => "be"
      | TokenIds.tk_new() => "new"
      | TokenIds.tk_flet() | TokenIds.tk_let() => "let"
      | TokenIds.tk_fvar() | TokenIds.tk_var() => "var"
      | TokenIds.tk_embed() => "embed"
      else
        ""
      end
    if (keyword != "") and _is_on_word(node, keyword, cursor) then
      return true
    end
    for child in node.children() do
      match child.id()
      | TokenIds.tk_iso() | TokenIds.tk_trn() | TokenIds.tk_ref()
      | TokenIds.tk_val() | TokenIds.tk_box() | TokenIds.tk_tag()
      =>
        if _is_on_word(child, child.get_print(), cursor) then return true end
      end
    end
    false

  fun _is_after_name(node: AST box, cursor: Position): Bool =>
    """
    Return whether `cursor` is after the name of a variable, a field or a type,
    or on something that the compiler named, so that its name isn't in the
    source. The index can find `node` there, because a capability that isn't in
    the source has three characters too. For a lambda type, it's at the `}`. The
    `{` stands for the type.
    """
    let name = ASTIdentifier.identifier_node(node)
    let is_added = try (name.token_value() as String).at("$") else false end
    match node.id()
    | TokenIds.tk_param() =>
      // The hover shows the nice name, such as `p1` in a lambda type.
      name.nice_name().at("$")
    | TokenIds.tk_let() | TokenIds.tk_var()
    | TokenIds.tk_flet() | TokenIds.tk_fvar() | TokenIds.tk_embed()
    =>
      is_added or (cursor > name.span()._2)
    | TokenIds.tk_nominal() | TokenIds.tk_typealiasref()
    | TokenIds.tk_typeparamref()
    =>
      if is_added then
        let columns = Columns(node)
        not SourceScanner.at(columns.source, columns.index(cursor), '{')
      else
        cursor > name.span()._2
      end
    else
      false
    end

  fun _is_on_word(node: AST box, word: String, cursor: Position): Bool =>
    let start = node.position()
    (cursor.line() == start.line()) and
      (cursor.column() >= start.column()) and
      (cursor.column() < (start.column() + word.size())) and
      SourceText.has_name(node, word)

  fun ref _parse_position(
    request: RequestMessage val
  ): ((I64, I64) | None) =>
    """
    Extract line and column from request params.
    Sends error response and returns None if invalid.
    """
    try
      let nav = JSONNav(request.params)("position")
      let l = nav("line").as_i64()? // 0-based
      let c = nav("character").as_i64()? // 0-based
      (l, c)
    else
      _channel.send(
        ResponseMessage.create(
          request.id,
          None,
          ResponseError(ErrorCodes.invalid_params(), "Invalid position")))
      None
    end

  fun ref _find_node_and_file(
    document_path: String,
    line: I64,
    column: I64): ((AST box, SourceFile val, Position) | None)
  =>
    """
    Find the AST node and its file at the given position of the client. Also
    return that position as the compiler counts it.
    Returns None if the document or file is not found,
    or no node exists at that position.
    """
    match _get_index_and_file(document_path)
    | (let index: PositionIndex val, let f: SourceFile val) =>
      let position = Columns(f.ast).ast_position(line, column)
      match index.find_node_at(position.line(), position.column())
      | let node: AST box => (node, f, position)
      end
    end

  fun ref _find_named_node(
    document_path: String,
    line: I64,
    column: I64,
    bare_types: Bool = false)
    : ((_NameAtCursor, SourceFile val, LspPositionRange) | None)
  =>
    """
    Return the node and the range of its name at the cursor. For a type
    used as a value, such as `None`, return the implicit constructor reference.
    Pass `bare_types = true` to select the written type instead.
    """
    match _get_index_and_file(document_path)
    | (let index: PositionIndex val, let f: SourceFile val) =>
      let cursor = Columns(f.ast).ast_position(line, column)
      let indexed = index.find_node_at(cursor.line(), cursor.column())
      match indexed
      | let node: AST box =>
        if (not bare_types) and CallHierarchy._is_synthetic_newref(node) then
          (let first, let last) = _NameRange(node)
          return (node, f, Columns(node).range(first, last))
        end
      end
      match _NameRange.node_at(f.ast, cursor)
      | (let node: _NameAtCursor, let range: LspPositionRange) =>
        (node, f, range)
      else
        match indexed
        | let node: AST box =>
          (let first, let last) = _NameRange(node)
          (node, f, Columns(node).range(first, last))
        end
      end
    end

  fun ref _find_method_node(
    document_path: String,
    sel_line: I64,
    sel_col: I64): (AST box | None)
  =>
    """
    Resolve the method AST node at the given position. Returns None when the
    document has not been compiled or no method node is found at that position.
    """
    if (sel_line < 0) or (sel_col < 0) then
      return None
    end
    match _find_node_and_file(document_path, sel_line, sel_col)
    | (let node: AST box, _, _) =>
      CallHierarchy._method_for_node(node)
    end

  fun ref _find_entity_node(
    document_path: String,
    sel_line: I64,
    sel_col: I64): (AST box | None)
  =>
    """
    Resolve the entity AST node at the given position. Returns None when the
    document has not been compiled or no entity node is found at that position.
    """
    if (sel_line < 0) or (sel_col < 0) then
      return None
    end
    match _find_node_and_file(document_path, sel_line, sel_col)
    | (let node: AST box, _, _) =>
      TypeHierarchy._entity_for_node(node)
    end

  fun ref _get_index_and_file(
    document_path: String): ((PositionIndex val, SourceFile val) | None)
  =>
    """
    Returns the position index and compiled module for the given document
    path, or None if the document is not in any workspace, has not yet
    been compiled, or its index is not yet available.
    """
    try
      let mod_state = this._find_workspace_module(document_path)?
      match \exhaustive\ mod_state.get_document(document_path)
      | let doc: DocumentState =>
        match (doc.position_index(), doc.file())
        | (let index: PositionIndex val, let source_file: SourceFile val) =>
          (index, source_file)
        else
          this._channel.log(
            "No index or module available for " + document_path)
          None
        end

      else
        this._channel.log("No document state available for " + document_path)
        None
      end
    else
      this._channel.log(
        "No package state available for document: " + document_path)
      None
    end

  fun _build_hover_response(hover_text: String, ast: AST box): JSONValue =>
    """
    Build the LSP Hover response JSON from hover text and AST node.
    """
    let hover_contents = JSONObject
      .update("kind", "markdown")
      .update("value", hover_text)

    (let start_pos, let end_pos) =
      match ast.id()
      | TokenIds.tk_newref() | TokenIds.tk_newberef()
      | TokenIds.tk_let() | TokenIds.tk_var()
      | TokenIds.tk_param() =>
        _NameRange(ast)
      else
        // The name of a lambda type isn't in the source. Its span is all of the
        // type, and `_NameRange` has only the `{`.
        ASTIdentifier.identifier_node(ast).span()
      end
    let hover_range = Columns(ast).range(start_pos, end_pos)

    JSONObject
      .update("contents", hover_contents)
      .update("range", hover_range.to_json())

  be document_highlight(document_uri: String, request: RequestMessage val) =>
    """
    Handle textDocument/documentHighlight request.
    """
    this._channel.log("Handling textDocument/documentHighlight")
    (let line, let column) =
      match \exhaustive\ _parse_position(request)
      | (let l: I64, let c: I64) => (l, c)
      | None => return
      end
    let document_path = this._paths.from_uri(document_uri)
    match _find_named_node(document_path, line, column)
    | (let node: _NameAtCursor, let f: SourceFile val, _) =>
      let highlights = DocumentHighlights.collect(node, f)
      var json_arr = JSONArray
      for (range, kind) in highlights.values() do
        json_arr =
          json_arr.push(
            JSONObject
              .update("range", range.to_json())
              .update("kind", kind))
      end
      this._channel.send(ResponseMessage(request.id, json_arr))
      return
    end
    this._channel.send(ResponseMessage.create(request.id, None))

  be implementation(document_uri: String, request: RequestMessage val) =>
    """
    Handle textDocument/implementation for a trait or interface method.
    """
    (let line, let column) =
      match \exhaustive\ _parse_position(request)
      | (let l: I64, let c: I64) => (l, c)
      | None => return
      end
    let path = _paths.from_uri(document_uri)
    let result =
      if (line >= 0) and (column >= 0) then
        match _get_index_and_file(path)
        | (_, let file: SourceFile) =>
          let cursor = Columns(file.ast).ast_position(line, column)
          match _NameRange.node_at(file.ast, cursor)
          | (let node: AST box, _) =>
            _Implementations.collect(node, _modules, _paths)
          end
        end
      end
    _channel.send(ResponseMessage(request.id, result))

  be references(document_uri: String, request: RequestMessage val) =>
    """
    Handle textDocument/references request.
    """
    this._channel.log("Handling textDocument/references")
    (let line, let column) =
      match \exhaustive\ _parse_position(request)
      | (let l: I64, let c: I64) => (l, c)
      | None => return
      end
    let include_declaration: Bool =
      try
        JSONNav(request.params)("context")("includeDeclaration").as_bool()?
      else
        true
      end
    let document_path = this._paths.from_uri(document_uri)
    match _find_named_node(document_path, line, column)
    | (let node: _NameAtCursor, _, _) =>
      let locations =
        References.collect(
          node,
          this._modules,
          include_declaration,
          this._paths)
      var json_arr = JSONArray
      for loc in locations.values() do
        json_arr = json_arr.push(loc.to_json())
      end
      this._channel.send(ResponseMessage(request.id, json_arr))
      return
    end
    this._channel.send(ResponseMessage.create(request.id, None))

  be prepare_rename(document_uri: String, request: RequestMessage val) =>
    """
    Handle textDocument/prepareRename request.

    Validates that the symbol at the given position can be renamed and returns
    its identifier range. The client uses this range to pre-select text in the
    rename dialog. Returns an error if the symbol is not renameable. See
    `Rename.target_of`.
    """
    this._channel.log("Handling textDocument/prepareRename")
    (let line, let column) =
      match \exhaustive\ _parse_position(request)
      | (let l: I64, let c: I64) => (l, c)
      | None => return
      end
    let document_path = this._paths.from_uri(document_uri)
    match
      _find_named_node(document_path, line, column where bare_types = true)
    | (let node: _NameAtCursor, _, let range: LspPositionRange) =>
      match Rename.target_of(node, this._modules, this._folders)
      | let message: String =>
        this._channel.send(
          ResponseMessage.create(
            request.id,
            None,
            ResponseError(ErrorCodes.request_failed(), message)))
        return
      end
      this._channel.send(ResponseMessage(request.id, range.to_json()))
      return
    end
    this._channel.send(ResponseMessage.create(request.id, None))

  be rename(document_uri: String, request: RequestMessage val) =>
    """
    Handle textDocument/rename request.
    """
    this._channel.log("Handling textDocument/rename")
    (let line, let column) =
      match \exhaustive\ _parse_position(request)
      | (let l: I64, let c: I64) => (l, c)
      | None => return
      end
    let new_name: String val =
      try
        JSONNav(request.params)("newName").as_string()?
      else
        this._channel.send(
          ResponseMessage.create(
            request.id,
            None,
            ResponseError(
              ErrorCodes.invalid_params(),
              "Missing or invalid newName")))
        return
      end
    if not _IsValidPonyIdentifier(new_name) then
      this._channel.send(
        ResponseMessage.create(
          request.id,
          None,
          ResponseError(
            ErrorCodes.invalid_params(),
            "newName is not a valid Pony identifier")))
      return
    end
    let document_path = this._paths.from_uri(document_uri)
    match
      _find_named_node(document_path, line, column where bare_types = true)
    | (let node: _NameAtCursor, _, _) =>
      match \exhaustive\ Rename.collect(
        node,
        this._modules,
        new_name,
        this._folders,
        this._paths)
      | let workspace_edit: JSONObject val =>
        this._channel.send(ResponseMessage(request.id, workspace_edit))
      | let err_msg: String val =>
        this._channel.send(
          ResponseMessage.create(
            request.id,
            None,
            ResponseError(ErrorCodes.request_failed(), err_msg)))
      end
      return
    end
    this._channel.send(ResponseMessage.create(request.id, None))

  be goto_definition(document_uri: String, request: RequestMessage val) =>
    """
    Handling the textDocument/definition request.
    """
    this._channel.log("handling " + request.method)
    (let line, let column) =
      match \exhaustive\ _parse_position(request)
      | (let l: I64, let c: I64) => (l, c)
      | None => return
      end
    let document_path = this._paths.from_uri(document_uri)
    match \exhaustive\ _find_node_and_file(document_path, line, column)
    | (let ast: AST box, _, _) =>
      this._channel.log(ast.debug())
      var json_arr = JSONArray
      for ast_definition in Members.definitions(ast).values() do
        match \exhaustive\ _node_location(ast_definition)
        | let loc: LspLocation val =>
          json_arr = json_arr.push(loc.to_json())
        | None =>
          this._channel.log(
            "No source file found for definition: " + ast_definition.debug())
        end
      end
      this._channel.send(ResponseMessage(request.id, json_arr))
      return
    | None => None
    end
    // send a null-response in every failure case
    this._channel.send(ResponseMessage.create(request.id, None))

  be type_definition(document_uri: String, request: RequestMessage val) =>
    """
    Handle textDocument/typeDefinition request.

    Finds the definition of the type of the symbol at the cursor position.
    E.g. for a local variable `x: MyClass`, this navigates to `MyClass`.
    """
    this._channel.log("handling textDocument/typeDefinition")
    (let line, let column) =
      match \exhaustive\ _parse_position(request)
      | (let l: I64, let c: I64) => (l, c)
      | None => return
      end
    let document_path = this._paths.from_uri(document_uri)
    match \exhaustive\ _find_node_and_file(document_path, line, column)
    | (let ast: AST box, _, _) =>
      this._channel.log(ast.debug())
      var json_arr = JSONArray
      match ast.ast_type()
      | let type_ast: AST =>
        for type_def in type_ast.definitions().values() do
          match \exhaustive\ _node_location(type_def)
          | let loc: LspLocation val =>
            json_arr = json_arr.push(loc.to_json())
          | None =>
            this._channel.log(
              "No source file found for type definition: " + type_def.debug())
          end
        end
      end
      this._channel.send(ResponseMessage(request.id, json_arr))
      return
    | None => None
    end
    // send a null-response in every failure case
    this._channel.send(ResponseMessage.create(request.id, None))

  be document_symbols(document_uri: String, request: RequestMessage val) =>
    """
    Handle textDocument/documentSymbol request.
    """
    this._channel.log("Handling textDocument/documentSymbol")
    this._handle_document_symbols(this._paths.from_uri(document_uri), request)

  fun ref _handle_document_symbols(
    document_path: String,
    request: RequestMessage val,
    pending: (Set[String] box | None) = None)
  =>
    """
    Answer a document symbols request. If the document has no result but its
    package is about to get one, wait for it, because some editors don't ask
    again.
    """
    try
      let mod_state: ModuleState = this._find_workspace_module(document_path)?
      match \exhaustive\ mod_state.get_document(document_path)
      | let doc: DocumentState =>
        if (doc.file() is None) and
          this._queue.is_expected(Path.dir(document_path), pending)
        then
          this._document_requests.push((document_path, request))
          return
        end
        var json_arr = JSONArray
        for symbol in doc.document_symbols().values() do
          json_arr = json_arr.push(symbol.to_json())
        end
        this._channel.send(ResponseMessage(request.id, json_arr))
        return
      | None =>
        this._channel.log("No document state available for " + document_path)
      end
    else
      this._channel.log(
        "No module state available for document: " + document_path)
    end
    // send a null-response in every failure case
    this._channel.send(ResponseMessage.create(request.id, None))

  be workspace_symbol(
    query: String val,
    request: RequestMessage val)
  =>
    """
    Handle workspace/symbol request.
    Collects symbols matching the query across all modules
    in this workspace.
    """
    this._channel.log("Handling workspace/symbol: '" + query + "'")
    let query_lower: String val = query.lower()
    var results = JSONArray
    for pkg_state in this._modules.values() do
      for doc_state in pkg_state.document_states() do
        let file_uri = this._paths.to_uri(doc_state.path)
        let top_symbols = doc_state.document_symbols()
        for symbol in top_symbols.values() do
          if _symbol_matches(symbol.name, query_lower) then
            results =
              results.push(
                JSONObject
                  .update("name", symbol.name)
                  .update("kind", symbol.kind)
                  .update(
                    "location",
                    JSONObject
                      .update("uri", file_uri)
                      .update("range", symbol.range.to_json())))
          end
          for child in symbol.children.values() do
            if _symbol_matches(child.name, query_lower) then
              results =
                results.push(
                  JSONObject
                    .update("name", child.name)
                    .update("kind", child.kind)
                    .update("containerName", symbol.name)
                    .update(
                      "location",
                      JSONObject
                        .update("uri", file_uri)
                        .update("range", child.range.to_json())))
            end
          end
        end
      end
    end
    this._channel.send(ResponseMessage(request.id, results))

  fun _node_location(node: AST box): (LspLocation val | None) =>
    """
    Builds an `LspLocation` for `node`. For a type parameter, it's the location
    of the declaration.

    Returns `None` if the node has no source file (e.g. synthesised nodes)
    or if the computed source span is inverted.
    """
    try
      let doc_path = node.source_file() as String val
      var written = node
      if node.id() == TokenIds.tk_typeparam() then
        match Members.declared_type_param(node)
        | let declared: AST => written = declared
        end
      end
      let range =
        match \exhaustive\
          ASTClampedRange(
            written, doc_path, Columns(written), SiblingBound(written))
        | let r: LspPositionRange => r
        | None => error
        end
      LspLocation(this._paths.to_uri(doc_path), range)
    else
      None
    end

  fun _symbol_matches(name: String, query_lower: String): Bool =>
    """
    Returns true if `name` matches `query_lower` (already lowercased).
    An empty query matches everything; otherwise a case-insensitive substring
    match is performed.
    """
    if query_lower.size() == 0 then
      return true
    end
    try
      name.lower().find(query_lower)?
      true
    else
      false
    end

  be document_diagnostic(document_uri: String, request: RequestMessage val) =>
    """
    Handle textDocument/diagnostic request.
    """
    this._channel.log("Handling textDocument/diagnostic")
    let document_path = this._paths.from_uri(document_uri)
    var diagnostics = pc.Vec[JSONValue]
    try
      let mod_state: ModuleState = this._find_workspace_module(document_path)?
      match \exhaustive\ mod_state.get_document(document_path)
      | let doc: DocumentState =>
        try
          diagnostics =
            diagnostics
              .concat(
                Iter[Diagnostic]((doc.diagnostics() as Array[Diagnostic] box)
                  .values())
              .map[JSONValue]({(diagnostic) => diagnostic.to_json() }))
        end
      | None =>
        this._channel.log(
          "[textDocument/diagnostic] No document state available for " +
          document_path)
      end
    else
      this._channel.log(
          "[textDocument/diagnostic] No module state available for: " +
          document_path)
    end
    this._channel.send(
      ResponseMessage.create(
        request.id,
        JSONObject
          .update("kind", "full")
          .update("resultId", this._compile_run.string())
          .update("items", JSONArray(diagnostics))
      )
    )

  be semantic_tokens(document_uri: String, request: RequestMessage val) =>
    """
    Return full semantic tokens for the compiled file, if available.
    """
    _handle_semantic_tokens(_paths.from_uri(document_uri), request)

  fun ref _handle_semantic_tokens(
    path: String,
    request: RequestMessage val,
    tokens: (Map[String, (JSONObject | None)] | None) = None,
    pending: (Set[String] box | None) = None)
  =>
    let legend = _client.semantic_tokens
    let dir = Path.dir(path)
    // An editor may send its only request before compilation finishes.
    // On save, even an available file can have the wrong token positions.
    if legend.enabled() and _queue.is_expected(dir, pending) then
      _document_requests.push((path, request))
      return
    end
    match tokens
    | let batch: Map[String, (JSONObject | None)] =>
      try
        _channel.send(ResponseMessage(request.id, batch(path)?))
        return
      end
    end
    let result =
      if legend.enabled() and not _errors.contains(dir) then
        try
          let state = _find_workspace_module(path)?
          if state.is_outdated() then error end
          let doc = state.get_document(path) as DocumentState
          let file = doc.file() as SourceFile
          _SemanticTokens(file, legend)
        end
      end
    match tokens
    | let batch: Map[String, (JSONObject | None)] => batch(path) = result
    end
    _channel.send(ResponseMessage(request.id, result))

  be inlay_hint(document_uri: String, request: RequestMessage val) =>
    """
    Handle textDocument/inlayHint request.
    """
    this._channel.log("Handling textDocument/inlayHint")
    let document_path = this._paths.from_uri(document_uri)
    try
      let mod_state: ModuleState = this._find_workspace_module(document_path)?
      match \exhaustive\ mod_state.get_document(document_path)
      | let doc: DocumentState =>
        match \exhaustive\ doc.file()
        | let source_file: SourceFile val =>
          let range: (None | (I64, I64, I64, I64)) =
            try
              let p = request.params
              let sl = JSONNav(p)("range")("start")("line").as_i64()?
              let sc = JSONNav(p)("range")("start")("character").as_i64()?
              let el = JSONNav(p)("range")("end")("line").as_i64()?
              let ec = JSONNav(p)("range")("end")("character").as_i64()?
              (sl, sc, el, ec)
            else
              None
            end
          let hints = InlayHints.collect(source_file, range)
          var json_arr = JSONArray
          for hint in hints.values() do
            json_arr = json_arr.push(hint)
          end
          this._channel.send(ResponseMessage(request.id, json_arr))
          return
        | None =>
          this._channel.log(
            "No module available for " + document_path)
        end
      | None =>
        this._channel.log(
          "No document state available for " + document_path)
      end
    else
      this._channel.log(
          "No module state available for " + document_path)
    end
    this._channel.send(ResponseMessage.create(request.id, None))

  be folding_range(document_uri: String, request: RequestMessage val) =>
    """
    Handle textDocument/foldingRange request.
    """
    this._channel.log("Handling textDocument/foldingRange")
    let document_path = this._paths.from_uri(document_uri)
    try
      let mod_state: ModuleState = this._find_workspace_module(document_path)?
      match \exhaustive\ mod_state.get_document(document_path)
      | let doc: DocumentState =>
        match \exhaustive\ doc.file()
        | let source_file: SourceFile val =>
          let fold_ranges = FoldingRanges.collect(source_file)
          var json_arr = JSONArray
          for range in fold_ranges.values() do
            json_arr = json_arr.push(range)
          end
          this._channel.send(ResponseMessage(request.id, json_arr))
          return
        | None =>
          this._channel.log(
            "No module available for " + document_path)
        end
      | None =>
        this._channel.log(
          "No document state available for " + document_path)
      end
    else
      this._channel.log(
        "No module state available for " + document_path)
    end
    this._channel.send(ResponseMessage.create(request.id, None))

  be selection_range(document_uri: String, request: RequestMessage val) =>
    """
    Handle textDocument/selectionRange request.

    Parses the `positions` array from the request params. For each position,
    finds the AST node under the cursor and builds a SelectionRange linked list
    from innermost to outermost. The response is a JSONArray parallel to the
    request positions array; entries are null when no node is found at a
    position. Returns null if the request has no valid `positions` array.
    """
    this._channel.log("Handling textDocument/selectionRange")
    let document_path = this._paths.from_uri(document_uri)

    // Each position maps to one response entry (null when no node found), so
    // the output array is always parallel to the input positions array.
    var out = JSONArray
    try
      let arr = JSONNav(request.params)("positions").as_array()?
      for pos_val in arr.values() do
        let entry: JSONValue =
          try
            let l = JSONNav(pos_val)("line").as_i64()?
            let c = JSONNav(pos_val)("character").as_i64()?
            match _find_node_and_file(document_path, l, c)
            | (let node: AST box, _, let cursor: Position) =>
              SelectionRanges.collect(node, document_path, cursor)
            else
              None
            end
          else
            None // malformed position entry — keep array parallel
          end
        out = out.push(entry)
      end
    else
      this._channel.send(
        ResponseMessage.create(
          request.id,
          None,
          ResponseError(
            ErrorCodes.invalid_params(),
            "Missing or invalid 'positions' array in selectionRange request")))
      return
    end
    this._channel.send(ResponseMessage(request.id, out))

  be signature_help(document_uri: String, request: RequestMessage val) =>
    """
    Handle textDocument/signatureHelp request.
    """
    this._channel.log("Handling textDocument/signatureHelp")
    (let line, let column) =
      match \exhaustive\ _parse_position(request)
      | (let l: I64, let c: I64) => (l, c)
      | None => return
      end
    let document_path = this._paths.from_uri(document_uri)
    match _get_index_and_file(document_path)
    | (let index: PositionIndex val, let f: SourceFile val) =>
      let cursor = Columns(f.ast).ast_position(line, column)
      // Scan the source text forward from the cursor, skipping whitespace
      // and commas, to find the next real token.  This handles the case
      // where the cursor is on a separator character or trailing whitespace
      // where no AST node exists — without magic column limits.
      (let tok_line, let tok_col) =
        match \exhaustive\ f.ast.source_contents()
        | let src: String box =>
          SignatureHelpSource.scan_to_token(
            src, cursor.line(), cursor.column())
        | None =>
          (cursor.line(), cursor.column())
        end
      match index.find_node_at(tok_line, tok_col)
      | let node: AST box =>
        match \exhaustive\ SignatureHelp.collect(
          node, tok_line, tok_col)
        | let result: JSONObject =>
          this._channel.send(ResponseMessage(request.id, result))
          return
        | None => None
        end
      end
    end
    this._channel.send(ResponseMessage.create(request.id, None))

  be call_hierarchy_prepare(
    document_uri: String,
    request: RequestMessage val)
  =>
    """
    Handle textDocument/prepareCallHierarchy request.
    """
    this._channel.log("Handling textDocument/prepareCallHierarchy")
    (let line, let column) =
      match \exhaustive\ _parse_position(request)
      | (let l: I64, let c: I64) => (l, c)
      | None => return
      end
    let document_path = this._paths.from_uri(document_uri)
    match \exhaustive\ _find_node_and_file(document_path, line, column)
    | (let node: AST box, _, _) =>
      match CallHierarchy.prepare(node, this._paths)
      | let result: JSONArray =>
        this._channel.send(ResponseMessage(request.id, result))
        return
      end
    | None => None
    end
    this._channel.send(ResponseMessage.create(request.id, None))

  be call_hierarchy_incoming_calls(
    document_uri: String,
    sel_line: I64,
    sel_col: I64,
    request: RequestMessage val)
  =>
    """
    Handle callHierarchy/incomingCalls request.
    """
    this._channel.log("Handling callHierarchy/incomingCalls")
    let document_path = this._paths.from_uri(document_uri)
    match _find_method_node(document_path, sel_line, sel_col)
    | let node: AST box =>
      match CallHierarchy.incoming_calls(node, this._modules, this._paths)
      | let result: JSONArray =>
        this._channel.send(ResponseMessage(request.id, result))
        return
      end
    end
    this._channel.send(ResponseMessage.create(request.id, None))

  be call_hierarchy_outgoing_calls(
    document_uri: String,
    sel_line: I64,
    sel_col: I64,
    request: RequestMessage val)
  =>
    """
    Handle callHierarchy/outgoingCalls request.
    """
    this._channel.log("Handling callHierarchy/outgoingCalls")
    let document_path = this._paths.from_uri(document_uri)
    let caller =
      match \exhaustive\ _find_method_node(document_path, sel_line, sel_col)
      | let method: AST box => method
      | None => _find_entity_node(document_path, sel_line, sel_col)
      end
    match caller
    | let node: AST box =>
      match CallHierarchy.outgoing_calls(node, this._modules, this._paths)
      | let result: JSONArray =>
        this._channel.send(ResponseMessage(request.id, result))
        return
      end
    end
    this._channel.send(ResponseMessage.create(request.id, None))

  be type_hierarchy_prepare(
    document_uri: String,
    request: RequestMessage val)
  =>
    """
    Handle textDocument/prepareTypeHierarchy request.
    """
    this._channel.log("Handling textDocument/prepareTypeHierarchy")
    (let line, let column) =
      match \exhaustive\ _parse_position(request)
      | (let l: I64, let c: I64) => (l, c)
      | None => return
      end
    let document_path = this._paths.from_uri(document_uri)
    match \exhaustive\ _find_node_and_file(document_path, line, column)
    | (let node: AST box, _, _) =>
      match TypeHierarchy.prepare(node, this._paths)
      | let result: JSONArray =>
        this._channel.send(ResponseMessage(request.id, result))
        return
      end
    | None => None
    end
    this._channel.send(ResponseMessage.create(request.id, None))

  be type_hierarchy_supertypes(
    document_uri: String,
    sel_line: I64,
    sel_col: I64,
    request: RequestMessage val)
  =>
    """
    Handle typeHierarchy/supertypes request.
    """
    this._channel.log("Handling typeHierarchy/supertypes")
    let document_path = this._paths.from_uri(document_uri)
    match _find_entity_node(document_path, sel_line, sel_col)
    | let node: AST box =>
      match TypeHierarchy.supertypes(node, this._paths)
      | let result: JSONArray =>
        this._channel.send(ResponseMessage(request.id, result))
        return
      end
    end
    this._channel.send(ResponseMessage.create(request.id, None))

  be type_hierarchy_subtypes(
    document_uri: String,
    sel_line: I64,
    sel_col: I64,
    request: RequestMessage val)
  =>
    """
    Handle typeHierarchy/subtypes request.
    """
    this._channel.log("Handling typeHierarchy/subtypes")
    let document_path = this._paths.from_uri(document_uri)
    match _find_entity_node(document_path, sel_line, sel_col)
    | let node: AST box =>
      match TypeHierarchy.subtypes(node, this._modules, this._paths)
      | let result: JSONArray =>
        this._channel.send(ResponseMessage(request.id, result))
        return
      end
    end
    this._channel.send(ResponseMessage.create(request.id, None))

  be dispose() =>
    for module_state in this._modules.values() do
      module_state.dispose()
    end
