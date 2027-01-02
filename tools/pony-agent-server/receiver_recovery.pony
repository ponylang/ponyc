use "pony_compiler"

use @cap_aliasing[None](cap: Pointer[I32], eph: Pointer[I32])
use @cap_can_recover[Bool](cap: I32)
// The compiler's table of the capabilities that can move into or out of an iso
// or a trn. `direction` is the enum `direction` in `src/libponyc/type/cap.h`.
use @cap_safetomove[Bool](into: I32, cap: I32, direction: I32)

class val Receiver
  """
  The capability of a value that you call a method on, and whether its type has
  a `^`.
  """
  let cap: String val
  let is_ephemeral: Bool

  new val create(cap': String val, is_ephemeral': Bool) =>
    cap = cap'
    is_ephemeral = is_ephemeral'

class val CallConditions
  """
  What a call needs so that the compiler can recover the receiver.
  `argument_caps` has an item for each parameter: the capabilities that the
  argument can have, or `None` if each argument that fits the parameter works.
  `return_usable` is "no" if you can't use the result, "depends" if
  `TypeCaps.is_known` is false, or `None` if you can use it.
  """
  let argument_caps: Array[(Array[String val] val | None)] val
  let return_usable: (String val | None)

  new val create(
    argument_caps': Array[(Array[String val] val | None)] val,
    return_usable': (String val | None))
  =>
    argument_caps = argument_caps'
    return_usable = return_usable'

class val TypeCaps
  """
  The capabilities in the type of a parameter or of a result, without the ones
  of primitives, which are always a `val`. A union, an intersection and a tuple
  can have several. For a type parameter, it can be `#share` or `#send`.
  `is_known` is false if a type argument decides a capability, or a type alias
  that is changed or generic.
  """
  let caps: Array[TokenId] val
  let is_known: Bool

  new val create(caps': Array[TokenId] val, is_known': Bool) =>
    caps = caps'
    is_known = is_known'

primitive ReadTypeCaps
  """
  Get the capabilities in the AST of a type.
  """
  fun apply(type_ast: AST box): TypeCaps =>
    """
    `is_known` is false in the result if the AST has a part that isn't clear.
    """
    let caps = recover trn Array[TokenId] end
    var is_known = true
    let todo = [as AST box: type_ast]
    try
      while todo.size() > 0 do
        let part = todo.pop()?
        match part.id()
        | TokenIds.tk_nominal() =>
          if part.definitions()(0)?.id() != TokenIds.tk_primitive() then
            caps.push(
              CapSubtyping.applied(part(3)?.id(), part(4)?.id()))
          end
        | TokenIds.tk_typeparamref() =>
          let cap = CapSubtyping.applied(part(1)?.id(), part(2)?.id())
          if
            (CapSubtyping.cap_string(cap).size() > 0) or
            (cap == TokenIds.tk_cap_share()) or
            (cap == TokenIds.tk_cap_send())
          then
            caps.push(cap)
          else
            is_known = false
          end
        | TokenIds.tk_uniontype()
        | TokenIds.tk_isecttype()
        | TokenIds.tk_tupletype() =>
          for child in part.children() do todo.push(child) end
        | TokenIds.tk_arrow() =>
          // Through `this`, a ref, a trn or a box stays one that can't move
          // out of an iso. Through a type parameter, it can become a val.
          let right = part(1)?
          let right_caps = apply(right)
          if part(0)?.id() == TokenIds.tk_thistype() then
            todo.push(right)
          else
            for cap in right_caps.caps.values() do
              if
                (cap == TokenIds.tk_ref()) or
                (cap == TokenIds.tk_trn()) or
                (cap == TokenIds.tk_box())
              then
                is_known = false
              else
                caps.push(cap)
              end
            end
            is_known = is_known and right_caps.is_known
          end
        | TokenIds.tk_typealiasref() =>
          match \exhaustive\ _alias_body(part)?
          | let body: AST box => todo.push(body)
          | None => is_known = false
          end
        else
          is_known = false
        end
      end
    else
      is_known = false
    end
    TypeCaps(consume caps, is_known)

  fun _alias_body(alias_ref: AST box): (AST box | None) ? =>
    """
    The type that an alias stands for, or `None` if the reference changes it
    with a type argument, a capability or a `!`.
    """
    let def = alias_ref.definitions()(0)?
    if
      (def(1)?.id() == TokenIds.tk_none()) and
      (alias_ref(2)?.id() == TokenIds.tk_none()) and
      (alias_ref(3)?.id() != TokenIds.tk_aliased())
    then
      def(3)?.child()
    end

primitive CantCall
  """
  No arguments make the call work.
  """

primitive ReceiverRecovery
  """
  The compiler's rules for a method call. You can call a `fun ref` on an `iso`
  if nothing mutable goes in or out: each argument, and the result if you use
  it, has a capability that can move into or out of the `iso`. See
  `check_receiver_subtype` in `src/libponyc/expr/call.c`.
  """
  fun apply(
    receivers: Array[Receiver] box,
    method_cap: String val,
    params: Array[(TypeCaps | None)] box,
    result: (TypeCaps | None))
    : (CallConditions | None | CantCall)
  =>
    """
    What a call needs, or `None` if each valid call works. A union has a
    receiver for each member. If one of them has to recover, this gives what
    works when all of them do. The compiler checks each member by itself, so it
    can also accept other calls.
    """
    if all_call_directly(receivers, method_cap) then return None end
    for receiver in receivers.values() do
      if
        not calls_directly(receiver, method_cap) and
        not _can_recover(receiver.cap, method_cap)
      then
        return CantCall
      end
    end

    var has_condition = false
    let argument_caps = recover trn Array[(Array[String val] val | None)] end
    for param in params.values() do
      match \exhaustive\ _argument_caps(receivers, param)
      | CantCall => return CantCall
      | let caps: (Array[String val] val | None) =>
        if caps isnt None then has_condition = true end
        argument_caps.push(caps)
      end
    end
    let return_usable = _return_usable(receivers, result)
    if has_condition or (return_usable isnt None) then
      CallConditions(consume argument_caps, return_usable)
    end

  fun all_call_directly(
    receivers: Array[Receiver] box,
    method_cap: String val)
    : Bool
  =>
    """
    Whether each receiver has the capability that the method needs.
    """
    for receiver in receivers.values() do
      if not calls_directly(receiver, method_cap) then return false end
    end
    true

  fun calls_directly(receiver: Receiver, method_cap: String val): Bool =>
    """
    Whether the receiver has the capability that the method needs. Without a
    `^`, the call uses an alias of it, as for a variable.
    """
    if method_cap == "" then
      // A bare method has no receiver.
      true
    elseif receiver.is_ephemeral then
      CapSubtyping.is_sub_ephemeral(receiver.cap, true, method_cap, false)
    else
      CapSubtyping.is_sub(CapSubtyping.alias(receiver.cap), method_cap)
    end

  fun _can_recover(cap: String val, method_cap: String val): Bool =>
    // As in `unisolated_mod` in `src/libponyc/type/cap.c`, only these change.
    ((cap == "iso") or (cap == "trn")) and
      @cap_can_recover(CapSubtyping.cap_id(method_cap))

  fun _argument_caps(
    receivers: Array[Receiver] box,
    param: (TypeCaps | None))
    : (Array[String val] val | None | CantCall)
  =>
    if not _can_move(receivers, TokenIds.tk_val(), _write()) then
      // Not even a primitive can move.
      return CantCall
    end

    let result = recover trn Array[String val] end
    var fitting: USize = 0
    for (name, is_ephemeral) in _all_argument_caps().values() do
      // An argument without a `^` is aliased too.
      let arg_cap = if is_ephemeral then name else CapSubtyping.alias(name) end
      if _fits(arg_cap, is_ephemeral, param) then
        fitting = fitting + 1
        if _can_move(receivers, CapSubtyping.cap_id(arg_cap), _write()) then
          result.push(if is_ephemeral then name + "^" else name end)
        end
      end
    end
    if result.size() == fitting then None else consume result end

  fun _return_usable(
    receivers: Array[Receiver] box,
    result: (TypeCaps | None))
    : (String val | None)
  =>
    if not _can_move(receivers, TokenIds.tk_val(), _extract()) then
      return "no"
    end
    match \exhaustive\ result
    | let result': TypeCaps =>
      for cap in result'.caps.values() do
        if not _can_move(receivers, cap, _extract()) then return "no" end
      end
      if result'.is_known then None else "depends" end
    | None => "depends"
    end

  fun _fits(
    cap: String val,
    is_ephemeral: Bool,
    param: (TypeCaps | None))
    : Bool
  =>
    """
    Whether an argument with the capability `cap` can be a value of at least one
    of the types in the parameter that aren't primitives. True if a type
    argument decides it.
    """
    match param
    | let param': TypeCaps =>
      for param_cap in param'.caps.values() do
        let name = CapSubtyping.cap_string(param_cap)
        // It has no name if it's a set such as `#share`.
        if
          (name == "") or
          CapSubtyping.is_sub_ephemeral(cap, is_ephemeral, name, false)
        then
          return true
        end
      end
      not param'.is_known
    else
      true
    end

  fun _can_move(
    receivers: Array[Receiver] box,
    cap: TokenId,
    direction: I32)
    : Bool
  =>
    for receiver in receivers.values() do
      if
        not @cap_safetomove(CapSubtyping.cap_id(receiver.cap), cap, direction)
      then
        return false
      end
    end
    true

  fun _write(): I32 => 0
  fun _extract(): I32 => 1

  fun _all_argument_caps(): Array[(String val, Bool)] val =>
    [ ("iso", true); ("trn", true); ("iso", false); ("trn", false)
      ("ref", false); ("val", false); ("box", false); ("tag", false) ]
