use "collections"
use "files"
use "json"
use "workspace"

primitive _Uninitialized is Equatable[_LspState]
  fun string(): String val =>
    "uninitialized"

  fun eq(that: box->_LspState): Bool =>
    that is _Uninitialized

primitive _Initialized is Equatable[_LspState]
  fun string(): String val =>
    "initialized"

  fun eq(that: box->_LspState): Bool =>
    that is _Initialized

primitive _ShuttingDown is Equatable[_LspState]
  fun string(): String val =>
    "shutting down"

  fun eq(that: box->_LspState): Bool =>
    that is _ShuttingDown

type _LspState is
  (_Uninitialized | _Initialized | _ShuttingDown)

actor LanguageServer is (Notifier & RequestSender)
  """
  Main language server actor managing LSP lifecycle,
  message dispatch, and workspace routing.
  """
  let _channel: Channel
  let _compiler: LspCompiler
  var _mgr: (WorkspaceManager | None)
  let _env: Env
  let _file_auth: FileAuth
  var _state: _LspState = _Uninitialized
  var _settings: (Settings | None) = None
    """
    The settings that the compiler has. None before the first ones.
    """
  var _has_pushed_settings: Bool = false
    """
    Whether the last change from the client had settings for pony-lsp in it.
    """
  var _locations: Array[String] = Array[String]
    """
    The workspace folders, or `rootUri` and `rootPath`, as the client sent them.
    """
  var _expect_responses_for: Array[(RequestId, String, (ResponseNotify | None))]
  var _request_id_gen: I64
  var _client: (Client | None)

  new create(channel': Channel, env': Env, compiler': LspCompiler) =>
    channel'.set_notifier(this)
    _channel = channel'
    _compiler = compiler'
    _env = env'
    _file_auth = FileAuth(env'.root)
    _expect_responses_for = _expect_responses_for.create(4)
    _request_id_gen = I64(0)
    _client = None
    _mgr = None
    // _channel.log("PonyLSP Server ready")

  fun tag _get_document_uri(
    params: (JSONObject | JSONArray | None)
  ): String ? =>
    JSONNav(params)("textDocument")("uri").as_string()?

  fun tag _get_item_uri_and_sel(
    params: (JSONObject | JSONArray | None)
  ): (String, I64, I64) ? =>
    ( JSONNav(params)("item")("uri").as_string()?
    , JSONNav(params)("item")("selectionRange")("start")("line").as_i64()?
    , JSONNav(params)("item")("selectionRange")("start")("character")
        .as_i64()? )

  be handle_parse_error(err: ParseError val) =>
    this._channel.log("Parse Error: " + err.string(), Warning)

  fun ref _send_no_workspace(r: RequestMessage val) =>
    """
    Send an internal error response indicating no workspace was found,
    embedding the full raw request JSON as context.
    """
    this._channel.send(
      ResponseMessage.create(
        r.id,
        None,
        ResponseError(
          ErrorCodes.internal_error(),
          "[" + r.method + "] No workspace found for '" +
          r.json().print() + "'")))

  fun ref _send_no_workspace_for(r: RequestMessage val, uri: String val) =>
    """
    Send an internal error response indicating no workspace was found
    for the given document URI.
    """
    this._channel.send(
      ResponseMessage.create(
        r.id,
        None,
        ResponseError(
          ErrorCodes.internal_error(),
          "[" + r.method + "] No workspace found for '" + uri + "'")))

  fun ref _send_invalid_params(r: RequestMessage val, detail: String val) =>
    """
    Send an invalid params error response with the given detail message.
    """
    this._channel.send(
      ResponseMessage.create(
        r.id,
        None,
        ResponseError(ErrorCodes.invalid_params(), detail)))

  fun ref _route_doc(
    r: RequestMessage val,
    dispatch: {(WorkspaceManager, String val, RequestMessage val)} val)
  =>
    """
    Extract the textDocument URI from the request params, resolve its
    workspace, then call dispatch. Sends an internal error response if
    the URI is absent or has no matching workspace.
    """
    try
      let document_uri = _get_document_uri(r.params)?
      dispatch(this._mgr as WorkspaceManager, document_uri, r)
    else
      _send_no_workspace(r)
    end

  fun ref _route_prepare(
    r: RequestMessage val,
    dispatch: {(WorkspaceManager, String val, RequestMessage val)} val)
  =>
    """
    Like _route_doc, but sends an invalid params response if the
    textDocument URI is absent rather than folding that into the
    workspace-not-found error. Used for two-stage requests (prepare
    call/type hierarchy) where a missing URI is a client error, not a
    routing failure.
    """
    let document_uri =
      try
        _get_document_uri(r.params)?
      else
        _send_invalid_params(r, "[" + r.method + "] missing textDocument.uri")
        return
      end
    try
      dispatch(
        this._mgr as WorkspaceManager,
        document_uri,
        r)
    else
      _send_no_workspace_for(r, document_uri)
    end

  fun ref _route_item(
    r: RequestMessage val,
    dispatch: {(WorkspaceManager, String val, I64, I64,
      RequestMessage val)} val)
  =>
    """
    Extract the item URI and selection range start from the request
    params, resolve its workspace, then call dispatch. Sends an invalid
    params response if the item or selection range is absent. Used for
    call/type hierarchy resolve requests.
    """
    try
      (let item_uri, let sel_line, let sel_col) =
        _get_item_uri_and_sel(r.params)?
      dispatch(
        this._mgr as WorkspaceManager,
        item_uri,
        sel_line,
        sel_col,
        r)
    else
      _send_invalid_params(
        r, "[" + r.method + "] missing item or selectionRange.start")
    end

  fun ref handle_request(r: RequestMessage val) =>
    """
    Dispatch an incoming client request to the appropriate handler
    based on the current LSP lifecycle state and request method.
    """
    match this._state
    | _Uninitialized =>
      match r.method
      | Methods.initialize() => this.handle_initialize(r)
      else
        this._channel.send(
          ResponseMessage.create(
            r.id,
            None,
            ResponseError(
              ErrorCodes.server_not_initialized(),
              "Expected initialize, got " + r.method)))
      end
    | _Initialized =>
      this._channel.log("\n\n<-\n" + r.json().print())
      match \exhaustive\ r.method
      | Methods.text_document().inlay_hint() =>
        _route_doc(r, {(wm, uri, req) => wm.inlay_hint(uri, req) })
      | Methods.text_document().semantic_tokens_full() =>
        _route_doc(r, {(wm, uri, req) => wm.semantic_tokens(uri, req) })
      | Methods.text_document().references() =>
        _route_doc(r, {(wm, uri, req) => wm.references(uri, req) })
      | Methods.text_document().prepare_rename() =>
        _route_doc(r, {(wm, uri, req) => wm.prepare_rename(uri, req) })
      | Methods.text_document().rename() =>
        _route_doc(r, {(wm, uri, req) => wm.rename(uri, req) })
      | Methods.text_document().document_highlight() =>
        _route_doc(r, {(wm, uri, req) => wm.document_highlight(uri, req) })
      // In Pony, declaration and definition are the same location.
      | Methods.text_document().declaration()
      | Methods.text_document().definition() =>
        _route_doc(r, {(wm, uri, req) => wm.goto_definition(uri, req) })
      | Methods.text_document().implementation() =>
        _route_doc(r, {(wm, uri, req) => wm.implementation(uri, req) })
      | Methods.text_document().type_definition() =>
        _route_doc(r, {(wm, uri, req) => wm.type_definition(uri, req) })
      | Methods.text_document().hover() =>
        _route_doc(r, {(wm, uri, req) => wm.hover(uri, req) })
      | Methods.text_document().document_symbol() =>
        _route_doc(r, {(wm, uri, req) => wm.document_symbols(uri, req) })
      | Methods.text_document().folding_range() =>
        _route_doc(r, {(wm, uri, req) => wm.folding_range(uri, req) })
      | Methods.text_document().selection_range() =>
        _route_doc(r, {(wm, uri, req) => wm.selection_range(uri, req) })
      | Methods.text_document().diagnostic() =>
        _route_doc(r, {(wm, uri, req) => wm.document_diagnostic(uri, req) })
      | Methods.text_document().signature_help() =>
        _route_doc(r, {(wm, uri, req) => wm.signature_help(uri, req) })
      | Methods.text_document().prepare_call_hierarchy() =>
        _route_prepare(
          r, {(wm, uri, req) => wm.call_hierarchy_prepare(uri, req) })
      | Methods.call_hierarchy().incoming_calls() =>
        _route_item(
          r,
          {(wm, uri, l, c, req) =>
            wm.call_hierarchy_incoming_calls(uri, l, c, req)
          })
      | Methods.call_hierarchy().outgoing_calls() =>
        _route_item(
          r,
          {(wm, uri, l, c, req) =>
            wm.call_hierarchy_outgoing_calls(uri, l, c, req)
          })
      | Methods.text_document().prepare_type_hierarchy() =>
        _route_prepare(
          r, {(wm, uri, req) => wm.type_hierarchy_prepare(uri, req) })
      | Methods.type_hierarchy().supertypes() =>
        _route_item(
          r,
          {(wm, uri, l, c, req) =>
            wm.type_hierarchy_supertypes(uri, l, c, req)
          })
      | Methods.type_hierarchy().subtypes() =>
        _route_item(
          r,
          {(wm, uri, l, c, req) =>
            wm.type_hierarchy_subtypes(uri, l, c, req)
          })
      | Methods.workspace().symbol() =>
        let query =
          try
            JSONNav(r.params)("query").as_string()?
          else
            ""
          end
        try
          (this._mgr as WorkspaceManager).workspace_symbol(query, r)
        else
          // this is actually guarded against by checking for state being
          // initialized
          this._channel.send(
            ResponseMessage.create(
              r.id,
              None,
              ResponseError(
                ErrorCodes.request_failed(),
                "Workspace not initialized yet"
              )
            )
          )
        end
      | Methods.shutdown() =>
        this._state = _ShuttingDown
        this._channel.send(ResponseMessage.create(r.id, None))
      else
        this._channel.send(
          ResponseMessage.create(
            r.id,
            None,
            ResponseError(
              ErrorCodes.method_not_found(),
              "Method not implemented: " + r.method)))
      end
    | _ShuttingDown =>
      this._channel.send(
        ResponseMessage.create(
          r.id,
          None,
          ResponseError(ErrorCodes.invalid_request(), "shutting down")))
    end

  fun ref handle_response(r: ResponseMessage val) =>
    match this._state
    | _Initialized | _Uninitialized =>
      for i in Range[USize].till(0, this._expect_responses_for.size()) do
        try
          (let expected_request_id, let expected_method, let maybe_notify) =
            this._expect_responses_for(i)?
          if
            try
              RequestIds.eq(expected_request_id, (r.id as RequestId))
            else
              false
            end
          then
            // we got a matching response
            this._expect_responses_for.delete(i)?
            // handle the response
            match \exhaustive\ expected_method
            | Methods.workspace().semantic_tokens_refresh() => None
            | Methods.workspace().configuration() =>
              this.handle_configuration(r)
            | Methods.client().register_capability() =>
              this.handle_register_capability_response(r)
            | Methods.window().work_done_progress().create() =>
              this.handle_work_done_progress_create_response(r)
            | let other: String =>
              this._channel.log("Unhandled response method " + other)
            end
            match maybe_notify
            | let rn: ResponseNotify => rn.notify(expected_method, r)
            end
            return // no need to iterate further
          else
            this._channel.log("Unhandled response\n" + r.json().print())
          end
        end
      else
        this._channel.log("Not expecting any response")
      end
    | _ShuttingDown =>
      // ignore
      None
    end

  fun ref handle_notification(n: Notification val) =>
    match n.method
    | Methods.initialized() =>
      handle_initialized(n)
    | Methods.exit() =>
      this._channel.log("Exiting.")
      this.dispose()
      this._env.exitcode(
        if this._state is _ShuttingDown then
          0
        else
          1
        end)
      return
    | Methods.text_document().did_open() =>
      try
        let document_uri = _get_document_uri(n.params)?
        // TODO: extract params into class according to spec
        (this._mgr as WorkspaceManager).did_open(document_uri, n)
      else
        this._channel.log(
          "[" + n.method + "] No workspace found for '" +
          n.json().print() + "'")
      end
    | Methods.text_document().did_save() =>
      try
        let document_uri = _get_document_uri(n.params)?
        // TODO: extract params into class according to spec
        (this._mgr as WorkspaceManager).did_save(document_uri, n)
      else
        this._channel.log(
          "[" + n.method + "] No workspace found for '" +
          n.json().print() + "'")
      end
    | Methods.text_document().did_close() =>
      try
        let document_uri = _get_document_uri(n.params)?
        // TODO: extract params into class according to spec
        (this._mgr as WorkspaceManager).did_close(document_uri, n)
      else
        this._channel.log(
          "[" + n.method + "] No workspace found for '" +
          n.json().print() + "'")
      end
    | Methods.workspace().did_change_workspace_folders() =>
      try
        this.handle_did_change_workspace_folders(
          (n.params as JSONObject)("event")? as JSONObject)
      else
        this._channel.log("[" + n.method + "] Invalid or missing event")
      end
    | Methods.workspace().did_change_configuration()
    =>
      try
        let settings =
          JSONPathParser.compile("$.settings")?.query_one(n.params) as JSONValue
        this.handle_did_change_configuration(settings)
      else
        this._channel.log("[" + n.method + "] Invalid or missing settings")
      end
    else
      this._channel.log("Method not implemented: " + n.method)
    end

  be handle_message(msg: Message val) =>
    match msg
    | let r: RequestMessage val => handle_request(r)
    | let n: Notification val => handle_notification(n)
    | let r: ResponseMessage val => handle_response(r)
    end

  fun ref handle_initialize(msg: RequestMessage val) =>
    match msg.params
    | let params: JSONObject val =>
      // extract server_options from "initializationOptions"
      let server_options =
        try
          ServerOptions.from_json(
            params("initializationOptions")? as JSONObject)
        end
      let client = Client.from(params)
      this._client = client
      this._channel.log("Connected to client: " + client.string())
      this._locations = _initial_locations(client, params)
      this._mgr =
        WorkspaceManager.create(
          this._file_auth,
          this._channel,
          this,
          client,
          this._compiler
        )
      _set_folders()
      // update our request-id-gen to the first
      // message we received so we won't repeat it
      match msg.id
      | let msg_id: I64 => this._request_id_gen = msg_id + 1
      end
      this._channel.send(
        ResponseMessage.create(
          msg.id,
          JSONObject
            .update(
              "capabilities",
              client.semantic_tokens.advertise(
                JSONObject.update("workspace", _workspace_capabilities())
                .update("documentHighlightProvider", true)
                .update("hoverProvider", true)
                .update(
                  "textDocumentSync",
                  JSONObject
                    .update("change", I64(0))
                    .update("openClose", true)
                    .update("save", JSONObject.update("includeText", true)))
                .update("declarationProvider", true)
                .update("definitionProvider", true)
                .update("implementationProvider", true)
                .update("typeDefinitionProvider", true)
                .update("referencesProvider", true)
                .update(
                  "renameProvider",
                  JSONObject.update("prepareProvider", true))
                .update(
                  "diagnosticProvider",
                  JSONObject
                    .update("identifier", "pony-lsp")
                    .update("interFileDependencies", true)
                    .update("workspaceDiagnostics", false))
                .update("documentSymbolProvider", true)
                .update("foldingRangeProvider", true)
                .update("selectionRangeProvider", true)
                .update("workspaceSymbolProvider", true)
                .update(
                  "inlayHintProvider",
                  JSONObject.update("resolveProvider", false))
                .update(
                  "signatureHelpProvider",
                  JSONObject
                    .update(
                      "triggerCharacters",
                      JSONArray.push("(").push(","))
                    .update(
                      "retriggerCharacters",
                      JSONArray.push("(").push(",")))
                .update("typeHierarchyProvider", true)
                .update("callHierarchyProvider", true)))
            .update(
              "serverInfo",
              JSONObject
                .update("name", "Pony Language Server")
                .update("version", Version()))
        )
      )
      this._state = _Initialized
    end

  fun _workspace_capabilities(): JSONObject =>
    let folders =
      JSONObject.update("supported", true).update("changeNotifications", true)
    JSONObject.update("workspaceFolders", folders)

  fun _initial_locations(client: Client, params: JSONObject): Array[String] =>
    """
    Return the workspace folders from the initialize request. If the client
    supports them and sent a list, only that list counts. It can be empty while
    `rootUri` is a directory that isn't a project, such as the user's home.
    """
    let locations = Array[String]
    try
      let folders = params("workspaceFolders")? as JSONArray
      _add_folder_uris(locations, folders)
      if client.supports_workspace_folders() then return locations end
    end
    for key in ["rootUri"; "rootPath"].values() do
      try locations.push(params(key)? as String) end
    end
    locations

  fun _add_folder_uris(locations: Array[String], folders: JSONArray) =>
    for folder in folders.values() do
      try locations.push((folder as JSONObject)("uri")? as String) end
    end

  fun ref handle_did_change_workspace_folders(event: JSONObject) =>
    """
    Remove and add workspace folders. Removed ones are first, because a client
    can send the same directory in both.
    """
    let removed = Array[String]
    try _add_folder_uris(removed, event("removed")? as JSONArray) end
    let locations = Array[String]
    for location in this._locations.values() do
      if not removed.contains(location, {(a, b) => a == b }) then
        locations.push(location)
      end
    end
    try _add_folder_uris(locations, event("added")? as JSONArray) end
    this._locations = locations
    _set_folders()

  fun ref _set_folders() =>
    """
    Scan the workspace folders and pass them to the workspace manager.
    """
    let paths = recover trn Array[String] end
    for location in this._locations.values() do
      match \exhaustive\ _folder_path(location)
      | let path: String => paths.push(path)
      | None =>
        this._channel.log(
          "ignoring workspace folder, can't find it on this machine: " +
          location,
          Warning)
      end
    end
    let folders = WorkspaceFolders(this._file_auth, consume paths)
    let scanner = WorkspaceScanner(this._file_auth, this._channel)
    let modules = recover trn Array[ModuleData] end
    for folder in folders.folders.values() do
      modules.append(scanner.scan(folder.path))
    end
    try
      (this._mgr as WorkspaceManager).set_folders(folders, consume modules)
    end

  fun _folder_path(location: String): (String | None) =>
    """
    Return the path of a workspace location from the client, or None if it
    doesn't exist or isn't on this machine. A relative path is relative to the
    server's working directory. Some clients send it as a URI, such as
    `file://.`.
    """
    let path =
      match \exhaustive\ Uris.file_path(location)
      | let absolute: String => absolute
      | None =>
        Path.abs(
          if location.at("file://") then
            PercentEncoding.decode(location.trim(7))
          else
            location
          end)
      end
    if FilePath(_file_auth, path).exists() then path end

  fun ref _next_request_id(): RequestId =>
    this._request_id_gen = this._request_id_gen + 1

  fun ref handle_initialized(notification: Notification val) =>
    """
    Handle the initialized notification from the client.
    """
    try
      let client = this._client as Client
      if client.supports_configuration_dynamic_registration() then
        this.register_capability(
          Methods.workspace().did_change_configuration(), None)
      end
      if client.supports_configuration() then
        this.send_configuration_request()
        return
      end
    end
    // Without `workspace/configuration`, a client sends settings only when they
    // change, if at all. Don't wait for them.
    this._channel.log(
      "The client can't be asked for settings. Starting without any.")
    if this._settings is None then _apply_settings(Settings.empty()) end

  fun ref _apply_settings(settings: Settings) =>
    """
    Give the settings to the compiler, unless it already has the same ones. If
    they replace others, packages are compiled again.
    """
    match \exhaustive\ this._settings = settings
    | None => this._compiler.apply_settings(settings)
    | let old: Settings if old == settings => None
    | let _: Settings =>
      this._compiler.apply_settings(settings)
      try (this._mgr as WorkspaceManager).settings_changed() end
    end

  fun ref handle_did_change_configuration(settings: JSONValue val) =>
    """
    Handle a change of the client's settings, such as
    `{"pony-lsp": {"defines": ["FOO", "BAR"]}}`. If they have none for pony-lsp,
    ask the client for them.
    """
    this._channel.log(
      "Received didChangeConfiguration response: " +
      JSONPrinter.print(settings))
    try
      let own = (settings as JSONObject)("pony-lsp")? as JSONObject
      this._has_pushed_settings = true
      _apply_settings(Settings.from_json(own))
      return
    end
    this._has_pushed_settings = false
    // Some clients only say that something changed.
    try
      if (this._client as Client).supports_configuration() then
        this._channel.log("Requesting settings from client")
        this.send_configuration_request()
        return
      end
    end
    // Without any settings, it isn't known what changed.
    if settings isnt None then _apply_settings(Settings.empty()) end

  fun ref handle_configuration(r: ResponseMessage val) =>
    if r.err isnt None then
      this._channel.log("[workspace/configuration] " + r.string(), Warning)
      // The compiler waits for the first settings.
      if this._settings is None then _apply_settings(Settings.empty()) end
      return
    end
    let settings =
      try
        // LSPAny[] - we only read the first one,
        // as we only ever request settings for 1 item
        let json_settings = (r.result as JSONArray)(0)? as JSONObject
        this._channel.log(
          "Received workspace/configuration response = " +
          json_settings.print())
        Settings.from_json(json_settings)
      else
        this._channel.log("[workspace/configuration] No setting provided.")
        // Some clients don't look for the settings that they pushed.
        if this._has_pushed_settings then return end
        Settings.empty()
      end
    _apply_settings(settings)

  fun handle_register_capability_response(r: ResponseMessage val) =>
    // TODO: handle, check for error
    None

  fun handle_work_done_progress_create_response(r: ResponseMessage val) =>
    // TODO: handle, check for error
    None

  be send_request(
    method: String val,
    params: (JSONObject | JSONArray | None),
    notify: (ResponseNotify | None) = None)
  =>
    let request_id: RequestId = this._next_request_id()
    this._channel.send(
      RequestMessage.create(
        request_id,
        method,
        params
      )
    )
    this._expect_responses_for.push((request_id, method, notify))

  be register_capability(
    register_for_method: String val,
    register_options: JSONValue)
  =>
    """
    Register to the LSP client for a certain capability/method.
    """
    let id = register_for_method.hash()
    this.send_request(
      Methods.client().register_capability(),
      JSONObject
        .update(
          "registrations",
          JSONArray.push(
            JSONObject
              .update("id", id.string())
              .update("method", register_for_method)
              .update("registerOptions", register_options))
        )
    )

  be send_configuration_request() =>
    """
    Get all `pony-lsp`-scoped settings from the LSP client (editor).
    """
    this.send_request(
      Methods.workspace().configuration(),
      JSONObject
        .update(
          "items",
          JSONArray.push(JSONObject.update("section", "pony-lsp"))
        )
    )

  be dispose() =>
    try
      (this._mgr as WorkspaceManager).dispose()
    end
    this._channel.dispose()
