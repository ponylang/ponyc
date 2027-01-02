use "collections"
use "files"
use "itertools"

use "pony_compiler"

use ".."

class ModuleState
  """
  State of a compiled module, containing its files and document states.
  """
  var data: ModuleData
  let _documents: Map[String, DocumentState]
  let _channel: Channel
  var is_folder_removed: Bool = false
    """
    Whether the client removed the workspace folder that the module was in.
    """
  var _outdated_since: (USize | None) = None
    """
    The number of compilations that were started before the module became
    outdated, or None if it isn't.
    """
  var _module: FromCompilerRun[Module]
  var _compiler_run_id: USize

  new create(data': ModuleData, channel: Channel) =>
    data = data'
    _channel = channel
    _documents = _documents.create()
    _module = _module.empty()
    _compiler_run_id = 0

  fun ref set_data(data': ModuleData) =>
    """
    Replace what is known about the module from a scan of the workspace.
    """
    data = data'
    is_folder_removed = false

  fun ref set_folder_removed() =>
    is_folder_removed = true

  fun ref set_outdated(compilations: USize) =>
    """
    Record that the module must be compiled when one of its documents is opened,
    even if there is an earlier result. `compilations` is how many were started
    until now.
    """
    _outdated_since = compilations

  fun ref set_compiled(compilation: USize) =>
    """
    Record that a compilation included the module. `compilation` is how many
    were started until then, with this one. One that was started before the
    module became outdated doesn't count.
    """
    match _outdated_since
    | let since: USize if compilation > since => _outdated_since = None
    end

  fun is_outdated(): Bool =>
    """
    Return whether the module must be compiled when one of its documents is
    opened.
    """
    _outdated_since isnt None

  fun debug(): String val =>
    "Module " + this.data.folder.path + " (" + (
      try
        (module() as Module).qualified_name
      else
        ""
      end
    ) + "):\n\t" + "\n\t".join(
      Iter[(String box, DocumentState box)](_documents.pairs())
        .map[String]({(kv) =>
          kv._1 + " (" +
            if kv._2.file() isnt None then
              "M"
            else
              "_"
            end + ")"
        })
    )

  fun module(): (Module | None) =>
    _module.get(_compiler_run_id)

  fun get_document(document_path: String): (this->DocumentState | None) =>
    try
      _documents(document_path)?
    end

  fun has_document(document_path: String): Bool =>
    _documents.contains(document_path)

  fun document_paths(): Iterator[String val]^ =>
    _documents.keys()

  fun ref document_states(): Iterator[DocumentState ref]^ =>
    _documents.values()

  fun ref remove_document(document_path: String) ? =>
    _documents.remove(document_path)?._2.dispose()

  fun ref insert_new(document_path: String): DocumentState =>
    """
    Insert a new file by the given `document_path` into this module.
    """
    let doc_state = DocumentState.create(document_path, _channel)

    try
      // populate the document from the last compilation result if available
      let mod = module() as Module
      let f = mod.find_file(document_path) as SourceFile
      doc_state.update(_compiler_run_id, f)
    end
    _documents.insert(document_path, doc_state)

  fun ref ensure_document(document_path: String): DocumentState =>
    """
    Return the document state. Create it if necessary.
    """
    match \exhaustive\ get_document(document_path)
    | let d: DocumentState => d
    | None => insert_new(document_path)
    end

  fun ref update(result: Module val, run_id: USize) =>
    """
    Update the current module state with the result
    of the compilation run identified by `run_id`.
    """
    if run_id >= _compiler_run_id then
      _compiler_run_id = run_id
      _module.update(run_id, result)
      _channel.log("Updating module " + result.path)
      _channel.log(debug())
      // A file can disappear from disk while it is open in the editor.
      for (doc_path, doc_state) in _documents.pairs() do
        doc_state.update(run_id, result.find_file(doc_path))
      end
    end

  fun ref add_diagnostic(run_id: USize, diagnostic: Diagnostic) =>
    if run_id >= _compiler_run_id then
      _compiler_run_id = run_id
      // TODO: store package/document diagnostics
    end

  fun dispose() =>
    for doc_state in _documents.values() do
      doc_state.dispose()
    end

class DocumentState
  """
  State of a single document within a module.
  """
  let path: String
  let _channel: Channel
  var _file: FromCompilerRun[SourceFile val]
  var _diagnostics: FromCompilerRun[Array[Diagnostic] ref]
  var _position_index: FromCompilerRun[PositionIndex val]
  var _document_symbols: FromCompilerRun[Array[DocumentSymbol]]
  var _compiler_run_id: USize

  new create(path': String, channel': Channel) =>
    path = path'
    _channel = channel'
    _diagnostics = _diagnostics.empty()
    _file = _file.empty()
    _position_index = _position_index.empty()
    _document_symbols = _document_symbols.empty()
    _compiler_run_id = 0

  fun ref update(run_id: USize, file': (SourceFile val | None)) =>
    """
    Update the compiled data for this document. Clear it if the file is
    absent from this run. Ignore results from earlier runs.
    """
    if run_id < _compiler_run_id then return end
    _compiler_run_id = run_id
    _file.update(run_id, file')
    match \exhaustive\ file'
    | let f: SourceFile val =>
      _position_index.update(run_id, f.create_position_index())
      _document_symbols.update(run_id, DocumentSymbols.from_file(f, _channel))
    | None =>
      _position_index.update(run_id, None)
      _document_symbols.update(run_id, None)
    end

  fun ref add_diagnostic(run_id: USize, diagnostic: Diagnostic) =>
    // also accept diagnostics from the last/current run,
    // as they trickle in one after the other
    if run_id == _compiler_run_id then
      // same run, update diagnostics
      _diagnostics.update_with(
        run_id,
        {
          (diags: (Array[Diagnostic] | None)): Array[Diagnostic] =>
            match \exhaustive\ diags
            | let arr: Array[Diagnostic] =>
              arr.push(diagnostic)
              consume arr
            | None =>
              [diagnostic]
            end
        })
    elseif run_id > _compiler_run_id then
      // new run, discard old diagnostics
      _diagnostics.update(run_id, [diagnostic])
      // update compiler run id
      _compiler_run_id = run_id
    end

  fun box needs_compilation(): Bool =>
    (file() is None) and (diagnostics() is None)

  fun box file(): (SourceFile val | None) =>
    _file.get(_compiler_run_id)

  fun box diagnostics(): (Array[Diagnostic] box | None) =>
    _diagnostics.get(_compiler_run_id)

  fun box position_index(): (PositionIndex val | None) =>
    _position_index.get(_compiler_run_id)

  fun ref document_symbols(): Array[DocumentSymbol] =>
    """
    Get or create the current document symbols.
    """
    match file()
    | let f: SourceFile val =>
      let created = DocumentSymbols.from_file(f, _channel)
      _document_symbols.update(_compiler_run_id, created)
      created
    else
      // no file available yet, no document symbols available yet
      _channel.log("No file available yet for " + path)
      []
    end

  fun dispose() =>
    None

class ref FromCompilerRun[T: Any #read]
  """
  Something associated with a certain compiler run, identified by a `USize`.

  ## Staleness contract

  `update` and `update_with` accept any run ID `>=` the stored one, so that
  multiple writes within the same run (e.g. diagnostics trickling in) are all
  accepted, and advancing to a newer run is also accepted.

  `get` requires an exact `==` match. This is deliberate: a caller holding an
  older run ID must not receive data that was written for a newer run, and a
  caller holding a newer run ID must not receive stale data from an older run.
  The result is a window — between the first `add_diagnostic` call for a new
  run and the subsequent `update` call for that run — during which `get`
  returns `None` even though data exists. This keeps the visible state
  consistent: data only surfaces once the full state for a given run is ready.
  """
  var _thing: (T | None)
  var _compiler_run_id: USize

  new ref empty() =>
    _compiler_run_id = 0
    _thing = None

  new ref create(compiler_run_id': USize, thing': T) =>
    _compiler_run_id = compiler_run_id'
    _thing = thing'

  fun ref update(compiler_run_id': USize, new_thing: (T | None)) =>
    // ignore update if the compiler_run_id' is old
    if compiler_run_id' >= _compiler_run_id then
      _compiler_run_id = compiler_run_id'
      _thing = new_thing
    end

  fun ref update_with(
    compiler_run_id': USize, closure: {((T | None)): (T^ | None)}) =>
    """
    Execute the given closure on the current state
    of the encapsulated thing, which might be `None`.
    """
    if compiler_run_id' >= _compiler_run_id then
      _compiler_run_id = compiler_run_id'
      _thing = closure.apply(_thing)
    end

  fun get(current_run_id: USize): (this->T | None) =>
    if current_run_id == _compiler_run_id then
      _thing
    else
      None
    end
