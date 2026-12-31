primitive _CheckLinks
  fun apply(program: DocProgram, private': Bool): Array[String] =>
    let targets = _Targets(program, private')
    let errors = Array[String]
    for mod in program.modules.values() do
      _check(mod.qualified_name, mod.doc_string, targets, errors)
      for e in mod.public_types.values() do _entity(e, targets, errors) end
      if private' then
        for e in mod.private_types.values() do _entity(e, targets, errors) end
      end
    end
    errors

  fun _entity(e: DocEntity, targets: _Pages, errors: Array[String]) =>
    _check(e.tqfn, e.doc_string, targets, errors)
    for field in e.public_fields.values() do
      _check(e.tqfn + "." + field.name, field.doc_string, targets, errors)
    end
    let groups =
      [ e.constructors
        e.public_functions
        e.public_behaviours
        e.private_functions
        e.private_behaviours]
    for group in groups.values() do
      for m in group.values() do
        _check(e.tqfn + "." + m.name, m.doc_string, targets, errors)
      end
    end

  fun _check(
    source: String,
    doc: (String | None),
    targets: _Pages,
    errors: Array[String])
  =>
    match doc
    | let text: String if text.contains("](") =>
      let missing = Array[String]
      _DocLinks(text, targets, missing)
      for url in missing.values() do
        errors.push("error: " + source + ": unresolved API link " + url)
      end
    end
