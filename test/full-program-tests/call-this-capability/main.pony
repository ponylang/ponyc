// A program has to run the version of a `fun box` for the capability that the
// type checker gave `this`. Another version has other types in it. Each call
// here compiles only with the one capability of `this` that its name says. The
// exception is the one that uses the address of a method, where only the output
// shows the version.

use @call_compare[I32](self: C tag, h: Any val, ...)

class val Holder[A]
  new val create() => None

class K
  new create() => None

trait Takes
  fun box take(log: Array[String] ref,
    h: (Holder[this->String ref] | None))

trait Marked

class C is (Takes & Marked)
  new create() => None

  fun box take(log: Array[String] ref,
    h: (Holder[this->String ref] | None))
  =>
    log.push(
      match h
      | let _: Holder[this->String ref] => "same"
      | None => "another version"
      end)

  // The type can't name `this`, because a program can't take the address of
  // such a method.
  fun box compare(h: Any val): I32 =>
    match h
    | let _: Holder[this->String ref] => 0
    else
      1
    end

  fun box add(h: (Holder[this->String ref] | None)): String =>
    match h
    | let _: Holder[this->String ref] => "same"
    | None => "another version"
    end

  fun box eq(h: Holder[this->String ref]): Bool =>
    let any: Any val = h
    match any
    | let _: Holder[this->String ref] => true
    else
      false
    end

  fun box ne(h: Holder[this->String ref]): Bool => false

class D
  new create() => None

  fun box take(log: Array[String] ref,
    h: (Holder[this->String ref] | None))
  =>
    log.push("D")

class Cell[A]
  let item: A
  new create(a: A) => item = consume a

class Two[A, B]
  let pair: (A, B)
  new create(a: A, b: B) => pair = (consume a, consume b)

interface SourceOf[Give: #any*]
  fun ref get(): Give

type Source[V: K #any*, A] is SourceOf[V->A]

class Trns
  new create() => None
  fun ref get(): C trn^ => recover trn C end

primitive Calls
  fun trn_chain_box(log: Array[String] ref, c: C trn) =>
    (consume c).>take(log, Holder[String box])

  fun trn_call_ref(log: Array[String] ref, c: C trn) =>
    (consume c).take(log, Holder[String ref])

  fun iso_chain_ref(log: Array[String] ref, c: C iso) =>
    (consume c).>take(log, Holder[String ref])

  fun union_chain_box(log: Array[String] ref, c: (C trn | D trn)) =>
    (consume c).>take(log, Holder[String box])

  fun iso_union_chain_ref(log: Array[String] ref, c: (C iso | D iso)) =>
    (consume c).>take(log, Holder[String ref])

  fun union_call_ref(log: Array[String] ref, c: (C trn | D trn)) =>
    (consume c).take(log, Holder[String ref])

  fun intersection_chain_box(log: Array[String] ref,
    c: (Takes trn & Marked trn))
  =>
    (consume c).>take(log, Holder[String box])

  fun type_parameter_chain_box[A: C trn](log: Array[String] ref, c: A) =>
    (consume c).>take(log, Holder[String box])

  fun view_chain_box[T: K trn](log: Array[String] ref, s: Source[T^, C ref] ref)
  =>
    s.get().>take(log, Holder[String box])

  fun view_call_box[T: K trn, A: C ref](log: Array[String] ref,
    c: {(): T->A} val)
  =>
    c().take(log, Holder[String box])

  // The element is an iso^ (`this` is `ref`) if B is sendable, and a val
  // (`this` is `val`) if it isn't.
  fun tuple_call_val[B: Any #any](log: Array[String] ref, t: Two[C ref, B] iso)
  =>
    iftype B <: Any #send then
      (consume t).pair._1.take(log, Holder[String ref])
    elseif B <: Any ref then
      (consume t).pair._1.take(log, Holder[String val])
    end

  fun tuple_chain_box[B: Any #any](log: Array[String] ref,
    t: Two[C ref, B] iso)
  =>
    iftype B <: Any #send then
      (consume t).pair._1.>take(log, Holder[String ref])
    elseif B <: Any ref then
      (consume t).pair._1.>take(log, Holder[String val])
    end

  fun infix_box(log: Array[String] ref, c: Cell[C trn] ref) =>
    log.push(c.item + Holder[String box])

  fun pattern_box[T: K trn, A: C ref](log: Array[String] ref,
    c: {(): T->A} val, h: Holder[String box])
  =>
    log.push(match h | c() => "same" else "another version" end)

  // C calls the method on `c`, with `h`, and gives back what it returns.
  fun address_box[T: K trn, A: C ref](log: Array[String] ref,
    c: {(): T->A} val, h: Holder[String box])
  =>
    let c' = c()
    let result = @call_compare(c', h, addressof c'.compare)
    log.push(if result == 0 then "same" else "another version" end)

// A type that provides this gets a copy of each method, in which B is always
// sendable, so the open dispatched `this` reduces to `ref` along with the
// `iftype` branch.
trait Provided[B: Any #any]
  fun call_val(log: Array[String] ref, t: Two[C ref, B] iso) =>
    iftype B <: Any #send then
      (consume t).pair._1.take(log, Holder[String ref])
    elseif B <: Any ref then
      (consume t).pair._1.take(log, Holder[String val])
    end

  fun chain_box(log: Array[String] ref, t: Two[C ref, B] iso) =>
    iftype B <: Any #send then
      (consume t).pair._1.>take(log, Holder[String ref])
    elseif B <: Any ref then
      (consume t).pair._1.>take(log, Holder[String val])
    end

trait ProvidedView[T: K trn, A: C ref]
  fun view_box(log: Array[String] ref, c: {(): T->A} val) =>
    c().take(log, Holder[String box])

  fun pattern_box(log: Array[String] ref, c: {(): T->A} val,
    h: (Holder[String box], U8))
  =>
    log.push(match h | (c(), 1) => "same" else "another version" end)

class Closed is Provided[U8]
class Narrower[B: Any #send] is Provided[B]
class ClosedView is ProvidedView[K trn, C ref]

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    show("trn .>", {(log) => Calls.trn_chain_box(log, recover trn C end) })
    show("trn .", {(log) => Calls.trn_call_ref(log, recover trn C end) })
    show("iso .>", {(log) => Calls.iso_chain_ref(log, recover iso C end) })
    show("union .>", {(log) => Calls.union_chain_box(log, recover trn C end) })
    show("iso union .>", {(log) =>
      Calls.iso_union_chain_ref(log, recover iso C end) })
    show("intersection .>", {(log) =>
      Calls.intersection_chain_box(log, recover trn C end) })
    show("union .", {(log) => Calls.union_call_ref(log, recover trn C end) })
    show("type parameter .>", {(log) =>
      Calls.type_parameter_chain_box[C trn](log, recover trn C end) })
    show("view .>", {(log) => Calls.view_chain_box[K trn](log, Trns) })
    show("view .", {(log) =>
      Calls.view_call_box[K trn, C ref](log, {(): C trn => recover trn C end})
    })
    show("tuple iso^ .", {(log) =>
      Calls.tuple_call_val[U8](log, recover iso Two[C ref, U8](C, 1) end) })
    show("tuple val .", {(log) =>
      Calls.tuple_call_val[K ref](log, recover iso Two[C ref, K ref](C, K) end)
    })
    show("tuple iso^ .>", {(log) =>
      Calls.tuple_chain_box[U8](log, recover iso Two[C ref, U8](C, 1) end) })
    show("tuple val .>", {(log) =>
      Calls.tuple_chain_box[K ref](log, recover iso Two[C ref, K ref](C, K) end)
    })
    show("infix", {(log) =>
      Calls.infix_box(log, Cell[C trn](recover trn C end)) })
    show("pattern", {(log) =>
      Calls.pattern_box[K trn, C ref](log, {(): C trn => recover trn C end},
        Holder[String box])
    })
    show("address", {(log) =>
      Calls.address_box[K trn, C ref](log, {(): C trn => recover trn C end},
        Holder[String box])
    })

    show("provided .", {(log) =>
      Closed.call_val(log, recover iso Two[C ref, U8](C, 1) end) })
    show("provided .>", {(log) =>
      Closed.chain_box(log, recover iso Two[C ref, U8](C, 1) end) })
    show("provided to a generic class .", {(log) =>
      Narrower[U8].call_val(log, recover iso Two[C ref, U8](C, 1) end) })
    show("provided to a generic class .>", {(log) =>
      Narrower[U8].chain_box(log, recover iso Two[C ref, U8](C, 1) end) })
    show("provided view", {(log) =>
      ClosedView.view_box(log, {(): C trn => recover trn C end}) })
    show("provided pattern", {(log) =>
      ClosedView.pattern_box(log, {(): C trn => recover trn C end},
        (Holder[String box], 1)) })

  fun show(name: String, call: {(Array[String] ref)} val) =>
    let log = Array[String]
    call(log)
    _env.out.print(name + ": " + ", ".join(log.values()))
