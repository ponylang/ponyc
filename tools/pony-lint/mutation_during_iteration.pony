use "files"
use ast = "pony_compiler"

primitive MutationDuringIteration is ASTRule
  """
  Report calls to `fun ref` methods on the `HashMap`, `HashSet` or `Array`
  that a `for` loop iterates. Adding or removing entries can change which
  entries the loop visits.

  The rule checks `keys()`, `values()` and `pairs()`. It compares the bindings
  that the code uses, including fields, tuple elements and simple `let`
  aliases. Both calls must resolve to methods of the same collection class.
  For example, the rule misses a call through a `ResizableSeq` interface.
  It doesn't track reassignments or changes that a method makes to its
  arguments. It is off by default because some changes are intentional.
  """

  fun id(): String val => "safety/mutation-during-iteration"
  fun category(): String val => "safety"

  fun description(): String val =>
    "avoid mutating a collection while iterating over it"

  fun default_status(): RuleStatus => RuleOff

  fun required_pass(): ast.PassId => ast.PassExpr

  fun node_filter(): Array[ast.TokenId] val =>
    // The scanner matches for before the compiler lowers it to while.
    [ast.TokenIds.tk_for(); ast.TokenIds.tk_while()]

  fun check(node: ast.AST box, source: SourceFile val)
    : Array[Diagnostic val] val
  =>
    let targets = _IteratedCollections(node)
    if targets.size() > 0 then
      try
        let visitor = _MutationVisitor(targets, source.rel_path)
        node(1)?.visit(visitor)
        return visitor.diagnostics()
      end
    end
    recover val Array[Diagnostic val] end

primitive _IteratedCollections
  fun apply(loop: ast.AST box): Array[(ast.AST, ast.AST)] =>
    let targets = Array[(ast.AST, ast.AST)]
    // sugar_for in src/libponyc/pass/sugar.c puts one assignment per
    // iterator just before the while. An ordinary while has no such marker.
    var prev = loop.prev()
    while true do
      let binding = try prev as ast.AST else break end
      if binding.id() != ast.TokenIds.tk_assign() then break end
      try
        if not binding(0)?.has_annotation("ponyint_for_iterator") then
          break
        end
        let call = _Receiver.origin(binding(1)?)
        let method = _Receiver.method(call)?
        match method(1)?.nice_name()
        | "keys" | "values" | "pairs" =>
          for def in method.definitions().values() do
            let entity = _Receiver.owner(def)?
            if _is_collection(entity) then
              targets.push((method(0)?, entity))
            end
          end
        end
      end
      prev = binding.prev()
    end
    targets

  fun _is_collection(entity: ast.AST): Bool =>
    try
      let name = entity(0)?.nice_name()
      let module = (entity.parent() as ast.AST).parent() as ast.AST
      let program = module.parent() as ast.AST
      // program_load loads builtin first, even when it is the only module.
      let builtin = program.find_in_scope("$0") as ast.AST
      match name
      | "Array" => module == builtin
      | "HashMap" | "HashSet" =>
        let dir = Path.dir(builtin(0)?.source_file() as String)
        Path.dir(entity.source_file() as String) ==
          Path.join(Path.dir(dir), "collections")
      else
        false
      end
    else
      false
    end

primitive _Receiver
  fun owner(method': ast.AST): ast.AST ? =>
    let members = method'.parent() as ast.AST
    if members.id() == ast.TokenIds.tk_methodgroup() then
      (members.parent() as ast.AST).parent() as ast.AST
    else
      members.parent() as ast.AST
    end

  fun method(call: ast.AST box): ast.AST ? =>
    if call.id() != ast.TokenIds.tk_call() then error end
    let callee = call(0)?
    match callee.id()
    | ast.TokenIds.tk_funref() | ast.TokenIds.tk_funchain() =>
      // A generic call wraps the reference and its type arguments in a
      // node with the same token as the reference.
      if callee(1)?.id() == ast.TokenIds.tk_typeargs() then
        callee(0)?
      else
        callee
      end
    else
      error
    end

  fun origin(expr: ast.AST): ast.AST =>
    var node = expr
    try
      while true do
        match node.id()
        | ast.TokenIds.tk_seq() =>
          if node.num_children() != 1 then break end
          node = node(0)?
        | ast.TokenIds.tk_consume() => node = node(1)?
        | ast.TokenIds.tk_letref() =>
          let decl = node.definitions()(0)?
          let binding = decl.parent() as ast.AST
          if binding.id() != ast.TokenIds.tk_assign() then break end
          node = binding(1)?
        | ast.TokenIds.tk_call() =>
          let callee = method(node)?
          if callee.id() != ast.TokenIds.tk_funchain() then break end
          node = callee(0)?
        else
          break
        end
      end
    end
    node

  fun mutates(method': ast.AST, targets: Array[(ast.AST, ast.AST)] box): Bool =>
    // One member of a union can mutate its receiver while another member's
    // method with the same name only reads its receiver.
    for (target, entity) in targets.values() do
      try
        if _same(method'(0)?, target) then
          for def in method'.definitions().values() do
            if
              (def(0)?.id() == ast.TokenIds.tk_ref()) and
              (owner(def)? == entity)
            then
              return true
            end
          end
        end
      end
    end
    false

  fun _same(left: ast.AST, right: ast.AST): Bool =>
    let a = origin(left)
    let b = origin(right)
    if a == b then return true end
    if a.id() != b.id() then return false end
    try
      match a.id()
      | ast.TokenIds.tk_this() => true
      | ast.TokenIds.tk_letref() | ast.TokenIds.tk_varref()
      | ast.TokenIds.tk_paramref() =>
        a.definitions()(0)? == b.definitions()(0)?
      | ast.TokenIds.tk_tupleelemref() =>
        (a(1)?.get_print() == b(1)?.get_print()) and _same(a(0)?, b(0)?)
      | ast.TokenIds.tk_fletref() | ast.TokenIds.tk_fvarref()
      | ast.TokenIds.tk_embedref() =>
        // Other instances of the same class have the same field declaration.
        (a.definitions()(0)? == b.definitions()(0)?) and _same(a(0)?, b(0)?)
      else
        false
      end
    else
      false
    end

class ref _MutationVisitor is ast.ASTVisitor
  let _targets: Array[(ast.AST, ast.AST)]
  let _path: String
  embed _diagnostics: Array[Diagnostic val] = Array[Diagnostic val]

  new create(targets: Array[(ast.AST, ast.AST)], path: String) =>
    _targets = targets
    _path = path

  fun ref visit(node: ast.AST box): ast.VisitResult =>
    if node.id() == ast.TokenIds.tk_call() then
      try
        let method = _Receiver.method(node)?
        if _Receiver.mutates(method, _targets) then
          let name = method(1)?
          _diagnostics.push(
            Diagnostic(
              MutationDuringIteration.id(),
              "'" + name.nice_name() + "' can change the collection " +
                "this loop iterates over",
              _path,
              name.line(),
              name.pos()))
        end
      end
    end
    ast.Continue

  fun diagnostics(): Array[Diagnostic val] val =>
    _diagnostics.clone()
