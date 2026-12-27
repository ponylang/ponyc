use o = "../other"
use "collections"

interface val _Named
  fun name(): String

primitive Helper
  fun name(): String => "lib's Helper"

primitive _Secret
  fun name(): String => "lib's _Secret"

class Text

class Box[X: _Secret #read = _Secret, Y = X->Text]
  fun name(): String => "lib's Box"

class _Pair[X: Text #read, Y = X->Text ref]
  fun name(): String => "lib's _Pair"

type _Opt[X] is (X | None)

trait T
  fun all(): String =>
    let names = {(): String => Helper.name() + ", " + _Secret.name()}
    let lit = object
      let thing: _Opt[_Named] = o.Thing
      let box': Box = Box
      fun name(x: _Opt[o.Thing] = o.Thing): String =>
        match x
        | let t: o.Thing => t.name() + ", " + box'.name()
        else
          "none"
        end
    end
    names() + ", " + lit.name()

  fun default_argument(f: {(): String} val =
    {(): String => Helper.name() + ", " + _Secret.name()} val)
    : String
  =>
    f()

  fun pair(): String =>
    let l = {(p: _Pair[Text], m: Map[String, {()}]): String =>
      p.name() + " " + m.size().string()}
    let m = Map[String, {()}]
    m("a") = {() => None}
    m("b") = {() => None}
    l(_Pair[Text], m)
