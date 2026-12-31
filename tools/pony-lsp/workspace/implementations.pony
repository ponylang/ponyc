use ".."
use "collections"
use "files"
use "json"
use "pony_compiler"

primitive _Implementations
  """
  Find the bodies that implement a trait or interface method in the compiled
  workspace. A type implements a trait through its `is` clauses. It implements
  an interface through those or by having the interface's methods.
  """
  fun collect(
    node: AST box,
    modules: Map[String, ModuleState] box,
    paths: ClientPaths box)
    : (JSONArray | None)
  =>
    """
    Return None if `node` neither declares nor refers to a trait or interface
    method. Return each implementation location once, or an empty array if
    there are no matches.
    """
    let owners = Set[String]
    var name: String = ""
    for method in CallHierarchy._methods_for_node(node).values() do
      match Members.entity_of(method)
      | let owner: AST =>
        match owner.id()
        | TokenIds.tk_trait() | TokenIds.tk_interface() =>
          try owners.set(TypeHierarchy._owner_key(owner)?) end
          name = _Definition._name(method)
        end
      end
    end
    if owners.size() == 0 then return None end
    _ImplementationSearch(name, paths).collect(modules, owners)

class ref _ImplementationSearch
  let _name: String
  let _paths: ClientPaths box
  embed _current: Map[String, AST] = Map[String, AST]
  embed _columns: Map[String, Columns] = Map[String, Columns]
  embed _seen: Set[String] = Set[String]
  var _result: JSONArray = JSONArray

  new create(name: String, paths: ClientPaths box) =>
    _name = name
    _paths = paths

  fun ref collect(
    modules: Map[String, ModuleState] box,
    owners: Set[String] box)
    : JSONArray
  =>
    let concrete = Array[AST]
    for state in modules.values() do
      // A current type can provide a trait through a removed package.
      // Keep the path through it, but omit bodies in outdated packages.
      match state.module()
      | let mod: Module =>
        for file in mod.files() do
          for entity in file.ast.children() do
            match entity.id()
            | TokenIds.tk_trait() | TokenIds.tk_interface() =>
              try _current(TypeHierarchy._owner_key(entity)?) = entity end
            | TokenIds.tk_actor() | TokenIds.tk_class()
            | TokenIds.tk_primitive() | TokenIds.tk_struct() =>
              if state.is_outdated() then continue end
              concrete.push(entity)
            end
          end
        end
      end
    end
    let targets = Set[AST]
    for key in owners.values() do
      try targets.set(_current(key)?) end
    end
    let programs: _StructuralPrograms ref = _StructuralPrograms(modules)
    for entity in concrete.values() do
      if not _has_method(entity) then continue end
      let providers = TypeHierarchy._providers(entity, _current)
      if
        _is_provided(targets, providers) or
        programs.implements_any(entity, targets)
      then
        _add_methods(entity, providers, modules)
      end
    end
    programs.dispose()
    _result

  fun _has_method(entity: AST): Bool =>
    for member in Members(entity).values() do
      if
        CallHierarchy._is_method(member.id()) and
        (_Definition._name(member) == _name)
      then
        return true
      end
    end
    false

  fun _is_provided(targets: Set[AST] box, providers: Array[AST] box): Bool =>
    for provider in providers.values() do
      if targets.contains(provider) then return true end
    end
    false

  fun ref _add_methods(
    entity: AST,
    providers: Array[AST] box,
    modules: Map[String, ModuleState] box)
  =>
    // A concrete type can override some versions and inherit others.
    for member in Members(entity).values() do
      if not CallHierarchy._is_method(member.id()) then continue end
      if _Definition._name(member) != _name then continue end
      try
        if member(7)?.id() == TokenIds.tk_none() then continue end
        let method = _current_method(member, providers)?
        if method(7)?.id() == TokenIds.tk_none() then continue end
        let id = ASTIdentifier.identifier_node(method)
        let key = CallHierarchy._key(id)
        if _seen.contains(key) then continue end
        let path = id.source_file() as String
        if modules(Path.dir(path))?.is_outdated() then continue end
        let columns =
          try _columns(path)? else _columns.insert(path, Columns(id)) end
        if not _NameRange.is_written(method, columns) then continue end
        let uri = _paths.to_uri(path)
        (let first, let last) = id.span()
        let loc = LspLocation(uri, columns.range(first, last))
        _result = _result.push(loc.to_json())
        _seen.set(key)
      end
    end

  fun _current_method(member: AST, providers: Array[AST] box): AST ? =>
    if not member.is_inherited_code() then return member end
    // A dependent package can still have the old location of a default
    // after the editor saves the file that declares it.
    let written = _Definition._written(member)
    let owner = Members.entity_of(written) as AST
    let current = _current(TypeHierarchy._owner_key(owner)?)?
    if not providers.contains(current, {(a, b) => a == b }) then error end
    if current == owner then return written end
    for candidate in Members(current).values() do
      if (candidate.id() == written.id()) and
        (not candidate.is_inherited_code()) and
        (_Definition._name(candidate) == _name) and
        _same_guard(candidate(5)?, written(5)?)?
      then
        return candidate
      end
    end
    error

  fun _same_guard(a: AST, b: AST): Bool ? =>
    if a.id() != b.id() then return false end
    var first: USize = 0
    var last = a.num_children()
    match a.id()
    | TokenIds.tk_id() =>
      return (a.token_value() as String) == (b.token_value() as String)
    | TokenIds.tk_iftypeguard() =>
      // Only the subject and constraint affect the choice of version.
      last = 2
    | TokenIds.tk_nominal() | TokenIds.tk_typealiasref() =>
      // Package numbers change between compilations. Bare capability sets
      // have no definition. Compare their capabilities too.
      let left = a.definitions()
      let right = b.definitions()
      if left.size() != right.size() then return false end
      if (left.size() > 0) and
        (TypeHierarchy._owner_key(left(0)?)? !=
          TypeHierarchy._owner_key(right(0)?)?)
      then
        return false
      end
      if a.id() == TokenIds.tk_nominal() then
        first = 1
        last = 5
      end
    else
      if last != b.num_children() then return false end
    end
    while first < last do
      if not _same_guard(a(first)?, b(first)?)? then return false end
      first = first + 1
    end
    true
