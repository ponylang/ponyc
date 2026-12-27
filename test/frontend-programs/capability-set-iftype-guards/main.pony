class Text

class \nosupertype\ Hidden

struct St

interface HAny
  fun f[A: Any #any*](): Any tag
  fun f[A: Any #any*](): U8 iftype A <: Any #send*

class KAny
  fun f[A: Any #any*](): Any tag => None
  fun f[A: Any #any*](): U8 iftype A <: Any #send => 1
  fun f[A: Any #any*](): String iftype A <: Any #any* => "a"

interface HBare
  fun f[A: #any*](): Any tag
  fun f[A: #any*](): U8 iftype A <: #send*

class KBare
  fun f[A: #any*](): Any tag => None
  fun f[A: #any*](): U8 iftype A <: #send => 1
  fun f[A: #any*](): String iftype A <: #any* => "a"

trait SendDispatch
  fun tag pick[A: #any*](): String
  fun tag pick[A: #any*](): String iftype A <: #send

class SendImpl is SendDispatch
  fun tag pick[A: #any*](): String => "other"
  fun tag pick[A: #any*](): String iftype A <: #send* => "send*"

class Holder[A: #any*]
  fun tag kind(): String iftype A <: #read => "read"
  fun tag kind(): String => "other"

primitive Guards
  fun any_read[A: Any #any*](): Bool iftype A <: Any #read => true
  fun any_read[A: Any #any*](): Bool => false

  fun any_send[A: Any #any*](): Bool iftype A <: Any #send => true
  fun any_send[A: Any #any*](): Bool => false

  fun any_send_star[A: Any #any*](): Bool iftype A <: Any #send* => true
  fun any_send_star[A: Any #any*](): Bool => false

  fun any_share[A: #any*](): Bool iftype A <: Any #share => true
  fun any_share[A: #any*](): Bool => false

  fun bare_read[A: #any*](): Bool iftype A <: #read => true
  fun bare_read[A: #any*](): Bool => false

  fun bare_send[A: #any*](): Bool iftype A <: #send => true
  fun bare_send[A: #any*](): Bool => false

  fun bare_send_star[A: #any*](): Bool iftype A <: #send* => true
  fun bare_send_star[A: #any*](): Bool => false

  fun bare_share[A: #any*](): Bool iftype A <: #share => true
  fun bare_share[A: #any*](): Bool => false

  fun bare_alias[A: #any*](): Bool iftype A <: #alias => true
  fun bare_alias[A: #any*](): Bool => false

  fun bare_any[A: #any*](): Bool iftype A <: #any => true
  fun bare_any[A: #any*](): Bool => false

  fun bare_any_star[A: #any*](): Bool iftype A <: #any* => true
  fun bare_any_star[A: #any*](): Bool => false

  fun bare_send_eph[A: #any*](): Bool iftype A <: #send^ => true
  fun bare_send_eph[A: #any*](): Bool => false

  fun bare_any_eph[A: #any*](): Bool iftype A <: #any^ => true
  fun bare_any_eph[A: #any*](): Bool => false

  fun priority[A: #any*](): String iftype A <: #share => "share"
  fun priority[A: #any*](): String iftype A <: #send^ => "send^"
  fun priority[A: #any*](): String iftype A <: #send => "send"
  fun priority[A: #any*](): String iftype A <: #read => "read"
  fun priority[A: #any*](): String iftype A <: #any* => "any*"
  fun priority[A: #any*](): String => "none"

  fun and_val[A: Any #any*](): Bool
    iftype A <: Any #read and A <: Any #send => true
  fun and_val[A: Any #any*](): Bool => false

  fun or_read_send[A: #any*](): Bool
    iftype A <: #read or A <: #send => true
  fun or_read_send[A: #any*](): Bool => false

  fun tuple_guard[A: #any*, B: #any*](): Bool
    iftype (A, B) <: (#share, #send*) => true
  fun tuple_guard[A: #any*, B: #any*](): Bool => false

  fun alias_share[A: #any*](): Bool iftype A! <: #share => true
  fun alias_share[A: #any*](): Bool => false

  fun alias_read[A: #any](): Bool iftype A! <: Any #read => true
  fun alias_read[A: #any](): Bool => false

  fun eph_send[A: #any*](): Bool iftype A^ <: #send^ => true
  fun eph_send[A: #any*](): Bool => false

  fun check_any_sub[X: Any #any](): U8 =>
    iftype X <: HAny val then 1 else 2 end

  fun check_bare_sub[X: Any #any](): U8 =>
    iftype X <: HBare val then 1 else 2 end

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out
    show("Any #read", [
      Guards.any_read[Text iso^]()
      Guards.any_read[Text iso]()
      Guards.any_read[Text trn^]()
      Guards.any_read[Text trn]()
      Guards.any_read[Text ref]()
      Guards.any_read[Text val]()
      Guards.any_read[Text box]()
      Guards.any_read[Text tag]()
    ])
    show("Any #send", [
      Guards.any_send[Text iso^]()
      Guards.any_send[Text iso]()
      Guards.any_send[Text trn^]()
      Guards.any_send[Text trn]()
      Guards.any_send[Text ref]()
      Guards.any_send[Text val]()
      Guards.any_send[Text box]()
      Guards.any_send[Text tag]()
    ])
    show("Any #send*", [
      Guards.any_send_star[Text iso^]()
      Guards.any_send_star[Text iso]()
      Guards.any_send_star[Text trn^]()
      Guards.any_send_star[Text trn]()
      Guards.any_send_star[Text ref]()
      Guards.any_send_star[Text val]()
      Guards.any_send_star[Text box]()
      Guards.any_send_star[Text tag]()
    ])
    show("#read", [
      Guards.bare_read[Text iso^]()
      Guards.bare_read[Text iso]()
      Guards.bare_read[Text trn^]()
      Guards.bare_read[Text trn]()
      Guards.bare_read[Text ref]()
      Guards.bare_read[Text val]()
      Guards.bare_read[Text box]()
      Guards.bare_read[Text tag]()
    ])
    show("#send", [
      Guards.bare_send[Text iso^]()
      Guards.bare_send[Text iso]()
      Guards.bare_send[Text trn^]()
      Guards.bare_send[Text trn]()
      Guards.bare_send[Text ref]()
      Guards.bare_send[Text val]()
      Guards.bare_send[Text box]()
      Guards.bare_send[Text tag]()
    ])
    show("#send*", [
      Guards.bare_send_star[Text iso^]()
      Guards.bare_send_star[Text iso]()
      Guards.bare_send_star[Text trn^]()
      Guards.bare_send_star[Text trn]()
      Guards.bare_send_star[Text ref]()
      Guards.bare_send_star[Text val]()
      Guards.bare_send_star[Text box]()
      Guards.bare_send_star[Text tag]()
    ])
    show("#share", [
      Guards.bare_share[Text iso^]()
      Guards.bare_share[Text iso]()
      Guards.bare_share[Text trn^]()
      Guards.bare_share[Text trn]()
      Guards.bare_share[Text ref]()
      Guards.bare_share[Text val]()
      Guards.bare_share[Text box]()
      Guards.bare_share[Text tag]()
    ])
    show("#alias", [
      Guards.bare_alias[Text iso^]()
      Guards.bare_alias[Text iso]()
      Guards.bare_alias[Text trn^]()
      Guards.bare_alias[Text trn]()
      Guards.bare_alias[Text ref]()
      Guards.bare_alias[Text val]()
      Guards.bare_alias[Text box]()
      Guards.bare_alias[Text tag]()
    ])
    show("#any", [
      Guards.bare_any[Text iso^]()
      Guards.bare_any[Text iso]()
      Guards.bare_any[Text trn^]()
      Guards.bare_any[Text trn]()
      Guards.bare_any[Text ref]()
      Guards.bare_any[Text val]()
      Guards.bare_any[Text box]()
      Guards.bare_any[Text tag]()
    ])
    show("#any*", [
      Guards.bare_any_star[Text iso^]()
      Guards.bare_any_star[Text iso]()
      Guards.bare_any_star[Text trn^]()
      Guards.bare_any_star[Text trn]()
      Guards.bare_any_star[Text ref]()
      Guards.bare_any_star[Text val]()
      Guards.bare_any_star[Text box]()
      Guards.bare_any_star[Text tag]()
    ])
    show("#send^", [
      Guards.bare_send_eph[Text iso^]()
      Guards.bare_send_eph[Text iso]()
      Guards.bare_send_eph[Text trn^]()
      Guards.bare_send_eph[Text trn]()
      Guards.bare_send_eph[Text ref]()
      Guards.bare_send_eph[Text val]()
      Guards.bare_send_eph[Text box]()
      Guards.bare_send_eph[Text tag]()
    ])
    show("#any^", [
      Guards.bare_any_eph[Text iso^]()
      Guards.bare_any_eph[Text iso]()
      Guards.bare_any_eph[Text trn^]()
      Guards.bare_any_eph[Text trn]()
      Guards.bare_any_eph[Text ref]()
      Guards.bare_any_eph[Text val]()
      Guards.bare_any_eph[Text box]()
      Guards.bare_any_eph[Text tag]()
    ])
    show("and val", [
      Guards.and_val[Text iso^]()
      Guards.and_val[Text iso]()
      Guards.and_val[Text trn^]()
      Guards.and_val[Text trn]()
      Guards.and_val[Text ref]()
      Guards.and_val[Text val]()
      Guards.and_val[Text box]()
      Guards.and_val[Text tag]()
    ])
    show("or read send", [
      Guards.or_read_send[Text iso^]()
      Guards.or_read_send[Text iso]()
      Guards.or_read_send[Text trn^]()
      Guards.or_read_send[Text trn]()
      Guards.or_read_send[Text ref]()
      Guards.or_read_send[Text val]()
      Guards.or_read_send[Text box]()
      Guards.or_read_send[Text tag]()
    ])

    line("nosupertype bare #share", Guards.bare_share[Hidden val]())
    line("nosupertype Any #share", Guards.any_share[Hidden val]())
    line("struct tuple bare #share", Guards.bare_share[(St val, U8)]())
    line("struct tuple Any #share", Guards.any_share[(St val, U8)]())

    line("tuple match", Guards.tuple_guard[Hidden tag, Text iso^]())
    line("tuple miss first", Guards.tuple_guard[Hidden ref, Text iso^]())
    line("tuple miss second", Guards.tuple_guard[Hidden tag, Text trn^]())

    _out.print("priority iso^: " + Guards.priority[Text iso^]())
    _out.print("priority iso: " + Guards.priority[Text iso]())
    _out.print("priority trn^: " + Guards.priority[Text trn^]())
    _out.print("priority trn: " + Guards.priority[Text trn]())
    _out.print("priority ref: " + Guards.priority[Text ref]())
    _out.print("priority val: " + Guards.priority[Text val]())
    _out.print("priority box: " + Guards.priority[Text box]())
    _out.print("priority tag: " + Guards.priority[Text tag]())

    _out.print("KAny <: HAny: " + Guards.check_any_sub[KAny val]().string())
    _out.print("KBare <: HBare: " + Guards.check_bare_sub[KBare val]().string())

    show("A! <: #share", [
      Guards.alias_share[Text iso^]()
      Guards.alias_share[Text iso]()
      Guards.alias_share[Text trn^]()
      Guards.alias_share[Text trn]()
      Guards.alias_share[Text ref]()
      Guards.alias_share[Text val]()
      Guards.alias_share[Text box]()
      Guards.alias_share[Text tag]()
    ])
    show("A^ <: #send^", [
      Guards.eph_send[Text iso^]()
      Guards.eph_send[Text iso]()
      Guards.eph_send[Text trn^]()
      Guards.eph_send[Text trn]()
      Guards.eph_send[Text ref]()
      Guards.eph_send[Text val]()
      Guards.eph_send[Text box]()
      Guards.eph_send[Text tag]()
    ])
    line("mixed tuple A! <: Any #read",
      Guards.alias_read[(Text ref, Text val)]())
    line("mixed tuple trn val A! <: Any #read",
      Guards.alias_read[(Text trn, Text val)]())
    line("mixed tuple iso val A! <: Any #read",
      Guards.alias_read[(Text iso, Text val)]())
    let d: SendDispatch tag = SendImpl
    _out.print("trait iso^: " + d.pick[Text iso^]())
    _out.print("trait ref: " + d.pick[Text ref]())
    _out.print("holder val: " + Holder[Text val].kind())
    _out.print("holder tag: " + Holder[Text tag].kind())

  fun show(name: String, results: Array[Bool]) =>
    let caps = [
      "iso^"; "iso"; "trn^"; "trn"; "ref"; "val"; "box"; "tag"
    ]
    let held = Array[String]
    for (i, cap) in caps.pairs() do
      if try results(i)? else false end then held.push(cap) end
    end
    if held.size() == 0 then held.push("none") end
    _out.print(name + ": " + " ".join(held.values()))

  fun line(name: String, result: Bool) =>
    _out.print(name + ": " + result.string())
