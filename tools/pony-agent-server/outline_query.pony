use "pony_compiler"

class val OutlineMember
  """
  One member (method, behaviour, constructor, or field) of a type.
  """
  let name: String val
  let kind: String val
  let line: USize
  let partial: Bool
  let cap: (String val | None)

  new val create(
    name': String val,
    kind': String val,
    line': USize,
    partial': Bool,
    cap': (String val | None))
  =>
    name = name'
    kind = kind'
    line = line'
    partial = partial'
    cap = cap'

class val OutlineType
  """
  One type declared in a file, with its members.
  """
  let name: String val
  let kind: String val
  let line: USize
  let has_doc: Bool
  let members: Array[OutlineMember val] val

  new val create(
    name': String val,
    kind': String val,
    line': USize,
    has_doc': Bool,
    members': Array[OutlineMember val] val)
  =>
    name = name'
    kind = kind'
    line = line'
    has_doc = has_doc'
    members = members'

class val OutlineResult
  """
  The structural map of one source file.
  """
  let file: String val
  let types: Array[OutlineType val] val

  new val create(
    file': String val,
    types': Array[OutlineType val] val)
  =>
    file = file'
    types = types'

primitive OutlineQuery
  """
  List the types and members declared in a source file, with line
  numbers, so an agent can map a file before reading it.
  """

  fun apply(
    session: CompileSession box,
    file: String val)
    : (OutlineResult val | String val)
  =>
    """
    Return the types and members declared in `file`, or a string
    describing why the lookup failed.
    """
    let program =
      match \exhaustive\ session.program()
      | let p: Program val => p
      | None => return "no compiled program available"
      end

    let source_file =
      match \exhaustive\ ASTHelpers.find_file(program, file)
      | let sf: SourceFile val => sf
      | None => return "file not in compiled program: " + file
      end

    let types =
      recover val
        let t_arr = Array[OutlineType val]
        var child: (AST val | None) = source_file.ast.child()
        while true do
          match \exhaustive\ child
          | let node: AST val =>
            let kind = ExportsQuery._type_kind(node.id())
            if kind.size() > 0 then
              let tname: String val =
                try
                  match node(0)?.token_value()
                  | let s: String val => s
                  else "?"
                  end
                else
                  "?"
                end
              let has_doc: Bool =
                try
                  node(6)?.id() == TokenIds.tk_string()
                else
                  false
                end
              let members: Array[OutlineMember val] val =
                recover val
                  let m_arr = Array[OutlineMember val]
                  try
                    let member_list = node(4)?
                    var mc: (AST val | None) = member_list.child()
                    while true do
                      match \exhaustive\ mc
                      | let m: AST val =>
                        let mid = m.id()
                        if (mid == TokenIds.tk_fun()) or
                          (mid == TokenIds.tk_be()) or
                          (mid == TokenIds.tk_new())
                        then
                          let mname: String val =
                            try
                              match m(1)?.token_value()
                              | let s: String val => s
                              else "?"
                              end
                            else
                              "?"
                            end
                          let partial: Bool =
                            try
                              m(6)?.id() == TokenIds.tk_question()
                            else
                              false
                            end
                          let mcap: (String val | None) =
                            try
                              CapSubtyping.cap_string(m(0)?.id())
                            else
                              None
                            end
                          let mkind: String val =
                            if mid == TokenIds.tk_fun() then
                              "fun"
                            elseif mid == TokenIds.tk_be() then
                              "be"
                            else
                              "new"
                            end
                          m_arr.push(
                            OutlineMember(
                              mname, mkind, m.line(), partial, mcap))
                        elseif (mid == TokenIds.tk_fvar()) or
                          (mid == TokenIds.tk_flet()) or
                          (mid == TokenIds.tk_embed())
                        then
                          let fname: String val =
                            try
                              match m(0)?.token_value()
                              | let s: String val => s
                              else "?"
                              end
                            else
                              "?"
                            end
                          let fkind: String val =
                            if mid == TokenIds.tk_fvar() then
                              "var"
                            elseif mid == TokenIds.tk_flet() then
                              "let"
                            else
                              "embed"
                            end
                          m_arr.push(
                            OutlineMember(
                              fname, fkind, m.line(), false, None))
                        end
                        mc = m.sibling()
                      | None =>
                        break
                      end
                    end
                  end
                  m_arr
                end
              t_arr.push(
                OutlineType(tname, kind, node.line(), has_doc, members))
            end
            child = node.sibling()
          | None =>
            break
          end
        end
        t_arr
      end

    OutlineResult(source_file.file, types)
