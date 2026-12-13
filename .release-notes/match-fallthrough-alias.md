## Fix `match` letting a later case alias an `iso` that an earlier case exposed

A `match` on an ephemeral operand, such as `consume s`, checked each case against the operand on its own. An earlier case could bind the operand with a weaker capability, expose it through its guard, fail, and fall through to a later case that bound the same object as `iso`:

```pony
class Holder
  var alias: (String ref | None) = None
  new ref create() => None
  fun ref steal(s: String ref): Bool =>
    alias = s
    false

actor Main
  new create(env: Env) =>
    let h: Holder ref = Holder
    let s: String iso = recover iso String .> append("hi") end
    match consume s
    | let r: String ref if h.steal(r) => None
    | let i: String iso =>
      let v: String val = consume i
      match h.alias
      | let r2: String ref => r2.append("!")
      end
      env.out.print(v)
    end
```

This printed `hi!`: code changed a `String val` through a `String ref`. It is now a compile error.

An earlier case exposes the operand when its guard references a capture of the operand, or when a value pattern passes the operand to `eq()` or references such a capture. A later case uses the operand when it binds it or passes it to `eq()`. When one value can reach both, and the two capabilities can't refer to the same object, such as `iso` and `ref`, or `iso` and `box`, the later case is a compile error. A later case that no exposed value can reach still compiles, such as `| let s: String iso =>` after `| None =>` on a `(String iso | None)` operand.

Code that tests an `iso` capture in a guard and then captures `iso` again in a later case is now rejected, because the guard can keep or send the first capture:

```pony
match consume msg
| let m: Msg iso if m.urgent() => handle_urgent(consume m)
| let m: Msg iso => handle(consume m)
end
```

Match once and test in the case body instead:

```pony
match consume msg
| let m: Msg iso =>
  if m.urgent() then handle_urgent(consume m) else handle(consume m) end
end
```

A value pattern on such an operand, such as `| "quit" =>` before `| let s: String iso =>`, is also rejected: the pattern passes the operand to `eq()` as `String box`, and `box` and `iso` can't refer to the same object. Capture once and compare in the body instead: `| let s: String iso => if s == "quit" then ... else ... end`.
