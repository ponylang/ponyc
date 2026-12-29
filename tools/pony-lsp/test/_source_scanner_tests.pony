use ".."
use "pony_test"

primitive \nodoc\ _SourceScannerTests is TestList
  new make() => None

  fun tag tests(test: PonyTest) =>
    test(_BalanceTest)
    test(_AnnotationTest)

class \nodoc\ iso _AnnotationTest is UnitTest
  fun name(): String => "source_scanner/annotation"

  fun apply(h: TestHelper) ? =>
    let annotation = "\\hint'('\\\\')\\"
    h.assert_eq[USize](
      annotation.size(),
      SourceScanner.skip_quoted(annotation + " ref", 0, '\\')?)

class \nodoc\ iso _BalanceTest is UnitTest
  """
  The code is from `<` to `>`, and the result is from `{{` to `}}`. An arrow is
  `=}`.
  """
  fun name(): String => "source_scanner/balance"

  fun apply(h: TestHelper) =>
    for source in
      [ "{{<a>}} )"
        "{{<f(a>)}} )"
        "{{<f([{(a>)}])}})"
        "{{<f(a, (b), [c]>)}}"
        "{{<f(a> /* ) */ // )\n  )}}"
        "{{<f(a>)}} // )"
        "{{<f(\"a\" + \")\" + \"c\">)}}"
        "f({{<a, (b>)}})"
        "f({{<a>}})"
        "{{<f(a>}} + b)"
        "{{<f(a>}} + \"b\")"
        "{{<f((a>)}} + b)"
        "f({{(<a) + (b>)}})"
        "{{( (\n<a) + b) * c>}}"
        "f(a, b{{<) + c>}}"
        "{{<) + c>}}"
        "{{<f(if a then b> end)}}"
        "{{<f(if a then b> end}} + c)"
        "{{<f(if a then b>}} ending)"
        "{{<f({if a then b> end} val)}}"
        "{{<if a then (b> /* ) */)\n end}} end"
        "{{<if a then b elseif c then d> end}} end"
        "if a then {{<b>}} end"
        "{{<if a then if b then c end else d> end}}"
        "{{<match a | b if (c) =} d> end}} end"
        "{{<match a | (b, c) if c =} if d then e end> end}} end"
        "{{<match a | (1 | 2) if c =} d> end}} end"
        "{{<match a | let b: (C | D) if c =} d> end}} end"
        "{{<match a | let b: E[(C | D)] if c =} d> end}} end"
        "{{<fun f() iftype Athen <: B /* then */ =} b>}} end"
        "{{<match a | b if c and if d then e end =} f> end}} end"
        "{{<match a | b(if c then d else e end) if f =} g> end}} end"
        "{{<match a | b({() =} c}) if d =} e> end}} end"
        "{{<match a | b =} match c | d if e =} f end | g if h =} i> end}} end"
        "{{<match a | b(if c then d end) if e =} f> end}} end"
        "{{<match a | b if (if c then d end) =} e> end}} end"
        "{{<match a | b else if c then d> end end}} end"
        "{{<match a | b =} let f: (g | h) = if i then j> end end}} end"
        "{{<iftype A then b> end}} end"
        "{{<fun f() iftype A =} b>}} end"
        "{{<ifdef a then b> end}} end"
        "{{<while a do b> end}} end"
        "{{<for a in b do c> end}} end"
        "{{<repeat a until b> end}} end"
        "{{<with a = b do c> end}} end"
        "{{<try a> end}} end"
        "{{<recover val a> end}} end"
        "{{<object fun a() =} b> end}} end"
        "{{<\"if\" + forest>}} end"
        "{{<f(a: A> val^)}}"
        "{{<f(\"(\", \"\\\"(\", '(', '\\'(', x'>)}})"
        "{{<f(\"\"\"\n(\"\n\"\"\">)}})"
        "{{<f /* ( */ // (\n (a>)}})"
        "{{<f(\\(\\ a>)}})"
        "{{<f(a>}}" ].values()
    do
      let src: String ref =
        source.clone()
          .> remove("{{")
          .> remove("}}")
          .> remove("<")
          .> remove(">")
          .> replace("=}", "=>")
      try
        // Without the markers before it, and after the last character.
        let open = source.find("{{")?.usize()
        let first = source.find("<")?.usize() - 2
        let last = source.find(">")?.usize() - 4
        let close = source.find("}}")?.usize() - 5
        (let first', let last') = SourceScanner.balance(src, first, last)?
        h.assert_eq[USize](open, first', "first: " + source)
        h.assert_eq[USize](close, last', "last: " + source)
      else
        h.fail("error: " + source)
      end
    end
