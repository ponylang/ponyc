use "collections"
use "files"
use "pony_compiler"

use @implements_begin[Pointer[None]](
  program: Pointer[None] tag,
  strtab: Pointer[None] tag)
use @implements_end[None](checks: Pointer[None] tag)
use @implements_check[Bool](
  checks: Pointer[None] tag,
  sub_def: Pointer[None] tag,
  super_def: Pointer[None] tag)

class ref _StructuralPrograms
  """
  The compiled programs that the workspace's modules come from. The compiler can
  only compare two types that are in the same program.

  A check adds to the program although the program is `val`. So only the actor
  that has this object can use the programs.
  """
  let _modules: Map[String, ModuleState] box
  embed _programs: Array[_StructuralProgram] = Array[_StructuralProgram]

  new create(modules: Map[String, ModuleState] box) =>
    _modules = modules
    for state in modules.values() do
      match state.module()
      | let mod: Module =>
        try _add(mod.ast.parent() as AST) end
      end
    end

  fun ref _add(root: AST) =>
    for program in _programs.values() do
      if program.root == root then return end
    end
    _programs.push(_StructuralProgram(root))

  fun ref implements_any(entity: AST, targets: Set[AST] box): Bool =>
    """
    Return whether `entity` implements an interface in `targets`, other than
    the interface that the compiler makes for a lambda type. Return false if no
    program has both types, or if a package changed after each program that has
    them was compiled. The two types can be from different programs, because
    each is from the last compilation of its package.
    """
    for target in targets.values() do
      if
        (target.id() == TokenIds.tk_interface()) and
        (not _is_anonymous(target)) and
        _implements(entity, target)
      then
        return true
      end
    end
    false

  fun ref _implements(entity: AST, target: AST): Bool =>
    let anonymous = _is_anonymous(entity)
    for program in _programs.values() do
      if anonymous and (not program.has(entity)) then continue end
      try return program.implements(entity, target, _modules)? end
    end
    false

  fun _is_anonymous(entity: AST): Bool =>
    """
    Return whether the compiler made the name of `entity`. The same name can
    mean another type in another program.
    """
    try
      (entity(0)?.token_value() as String).at("$")
    else
      false
    end

  fun ref dispose() =>
    for program in _programs.values() do program.dispose() end

class ref _StructuralProgram
  let root: AST
  embed _packages: Map[String, AST] = Map[String, AST]
  // The types by name, for each package directory that a check has looked in.
  embed _entities: Map[String, Map[String, AST]] =
    Map[String, Map[String, AST]]
  var _is_current: (Bool | None) = None
  var _checks: Pointer[None] = Pointer[None]

  new create(root': AST) =>
    root = root'
    for package in root.children() do
      try
        let file = package(0)?.source_file() as String
        _packages(Path.dir(file)) = package
      end
    end

  fun has(entity: AST): Bool =>
    """
    Return whether `entity` is a node of this program.
    """
    try
      ((entity.parent() as AST).parent() as AST).parent() as AST == root
    else
      false
    end

  fun ref implements(
    entity: AST,
    target: AST,
    modules: Map[String, ModuleState] box)
    : Bool ?
  =>
    """
    Return whether `entity` implements `target`. Raise an error if this program
    doesn't have both types, or if a package in it has changed since it was
    compiled.
    """
    if not _check_current(modules) then error end
    let sub = _find(entity)?
    let super = _find(target)?
    if _checks.is_null() then
      _checks = @implements_begin(root.raw, root.strtab)
    end
    @implements_check(_checks, sub.raw, super.raw)

  fun ref _find(entity: AST): AST ? =>
    if has(entity) then return entity end
    let dir = Path.dir(entity.source_file() as String)
    let entities =
      try
        _entities(dir)?
      else
        let found = Map[String, AST]
        for file in _packages(dir)?.children() do
          for candidate in file.children() do
            try
              let name = candidate(0)?.token_value() as String
              if not name.at("$") then found(name) = candidate end
            end
          end
        end
        _entities(dir) = found
        found
      end
    entities(entity(0)?.token_value() as String)?

  fun ref _check_current(modules: Map[String, ModuleState] box): Bool =>
    match \exhaustive\ _is_current
    | let result: Bool => result
    | None =>
      // An unchanged type can inherit or name something in any other package.
      var result = true
      for (dir, package) in _packages.pairs() do
        let mod = try modules(dir)?.module() end
        match mod
        | let current: Module =>
          if not _same_source(package, current.ast) then
            result = false
            break
          end
        end
      end
      _is_current = result
      result
    end

  fun _same_source(a: AST, b: AST): Bool =>
    if a == b then return true end
    let texts = Map[String, String box]
    for file in b.children() do
      try
        let path = file.source_file() as String
        texts(path) = file.source_contents() as String box
      end
    end
    for file in a.children() do
      try
        let path = file.source_file() as String
        let text = file.source_contents() as String box
        (_, let other) = texts.remove(path)?
        if text != other then return false end
      else
        return false
      end
    end
    texts.size() == 0

  fun ref dispose() =>
    if not _checks.is_null() then @implements_end(_checks) end
    _checks = Pointer[None]
