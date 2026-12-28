use o = "../other"
use "collections"

interface val _SC02Named
  fun name_sc02(): String

primitive SC02Helper
  fun name_sc02(): String => "lib's Helper"

primitive _SC02Secret
  fun name_sc02(): String => "lib's _Secret"

class SC02Text

class SC02Box[X: _SC02Secret #read = _SC02Secret, Y = X->SC02Text]
  fun name_sc02(): String => "lib's Box"

class _SC02Pair[X: SC02Text #read, Y = X->SC02Text ref]
  fun name_sc02(): String => "lib's _Pair"

type _SC02Opt[X] is (X | None)

trait SC02T
  fun all(): String =>
    let names = {(): String => SC02Helper.name_sc02() + ", " + _SC02Secret.name_sc02()}
    let lit = object
      let thing: _SC02Opt[_SC02Named] = o.SC02Thing
      let box': SC02Box = SC02Box
      fun name_sc02(x: _SC02Opt[o.SC02Thing] = o.SC02Thing): String =>
        match x
        | let t: o.SC02Thing => t.name_sc02() + ", " + box'.name_sc02()
        else
          "none"
        end
    end
    names() + ", " + lit.name_sc02()

  fun default_argument(f: {(): String} val =
    {(): String => SC02Helper.name_sc02() + ", " + _SC02Secret.name_sc02()} val)
    : String
  =>
    f()

  fun pair(): String =>
    let l = {(p: _SC02Pair[SC02Text], m: Map[String, {()}]): String =>
      p.name_sc02() + " " + m.size().string()}
    let m = Map[String, {()}]
    m("a") = {() => None}
    m("b") = {() => None}
    l(_SC02Pair[SC02Text], m)
