use "collections"
use ast = "pony_compiler"

use @implements_begin[Pointer[_Implements]](
  program: Pointer[None] tag, strtab: Pointer[None] tag)
use @implements_check[Bool](
  checks: Pointer[_Implements] tag,
  sub_def: Pointer[None] tag,
  super_def: Pointer[None] tag)
use @implements_end[None](checks: Pointer[_Implements] tag)

primitive _Implements

class val _Matches
  let _empty: Array[DocEntity] val = recover val Array[DocEntity] end
  let _by_type: Map[String, Array[DocEntity] val] val

  new val create(by_type: Map[String, Array[DocEntity] val] val =
    recover val Map[String, Array[DocEntity] val] end)
  =>
    _by_type = by_type

  fun apply(tqfn: String): Array[DocEntity] val =>
    _by_type.get_or_else(tqfn, _empty)

class _Implementors
  embed _types: Array[(DocEntity, ast.AST)] = Array[(DocEntity, ast.AST)]

  fun ref add(mod: ast.Module val, docs: DocModule) =>
    for entities in [docs.public_types; docs.private_types].values() do
      for entity in entities.values() do
        if entity.kind is EntityTypeAlias then continue end
        match mod.ast.find_in_scope(entity.name)
        | let node: ast.AST => _types.push((entity, node))
        else
          // Each documented type came from a declaration in this module.
          _Unreachable()
        end
      end
    end

  fun build(program: ast.Program val): _Matches =>
    let matches = recover iso Map[String, Array[DocEntity] val] end
    let checks = @implements_begin(program.ast.raw, program.ast.strtab)
    for (parent, super_def) in _types.values() do
      if (parent.kind isnt EntityTrait) and (parent.kind isnt EntityInterface)
      then
        continue
      end
      let found = recover iso Array[DocEntity] end
      for (candidate, sub_def) in _types.values() do
        if candidate is parent then continue end
        if @implements_check(checks, sub_def.raw, super_def.raw) then
          found.push(candidate)
        end
      end
      if found.size() > 0 then matches(parent.tqfn) = consume found end
    end
    @implements_end(checks)
    _Matches(consume matches)
