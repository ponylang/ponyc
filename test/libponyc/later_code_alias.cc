#include <gtest/gtest.h>
#include <platform.h>

#include <string>

#include "util.h"

// The value of a control structure when other code runs after the value has
// been evaluated. That code can move the object into a val.
class LaterCodeAliasTest : public PassTest
{
protected:
  // Each program starts from a clean state, so that a test can check many.
  void compiles(const std::string& src)
  {
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }

  void fails(const std::string& src, const char* error,
    const char* second_error = NULL)
  {
    TearDown();
    SetUp();
    const char* errs[] = {error, second_error, NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }

  // `text` with each `@` replaced by `value`.
  static std::string fill(const char* text, const char* value)
  {
    std::string out;

    for(const char* p = text; *p != '\0'; p++)
    {
      if(*p == '@')
        out += value;
      else
        out += *p;
    }

    return out;
  }

  // A program where `later` and `cond` stand for the code that runs later.
  static std::string program(const std::string& methods,
    const std::string& statement)
  {
    return
      "class X\n"
      "  var n: U64 = 0\n"
      "  new create() => None\n"
      "class D\n"
      "  new create() => None\n"
      "  fun ref dispose() => None\n"
      "class I\n"
      "  new create() => None\n"
      "  fun ref has_next(): Bool => false\n"
      "  fun ref next(): U8 => 0\n"
      "actor Main\n"
      "  var _iso: X iso = recover iso X end\n"
      "  var _trn: X trn = recover trn X end\n"
      "  var _ref: X ref = X\n"
      "  var _val: X val = recover val X end\n"
      "  fun ref later() => None\n"
      "  fun ref cond(): Bool => false\n" +
      methods +
      "  new create(env: Env) =>\n"
      "    " + statement + "\n";
  }
};

// Each `@` is a value that is evaluated before other code runs.
static const char* const held[] =
{
  "(try @ then later() end)",
  "(try error else @ then later() end)",
  "(with d = D do @ end)",
  "(repeat @ until cond() end)",
  "(while cond() do @ else recover iso X end end)",
  "(for i in I do @ else recover iso X end end)",
  "(while true do try break @ then later() end else recover iso X end end)",
  "(while true do try error else break @ then later() end "
    "else recover iso X end end)",
  "(while true do with d = D do break @ end else recover iso X end end)",
  "(repeat try break @ then later() end until true end)",
  "(try (if cond() then @ else recover iso X end end) then later() end)",
  "(try if cond() then error end; try @ then later() end "
    "else recover iso X end end)",
  "(with d = D do try error else @ end end)",
  "(while true do try break if cond() then @ else @ end then later() end "
    "else recover iso X end end)",
  // The break leaves the outer loop, and crosses the try between the loops.
  "(while true do "
    "try while cond() do recover iso X end else break @ end then later() end "
    "else recover iso X end end)",
  "(while try if cond() then break @ end; true then later() end do "
    "recover iso X end else recover iso X end end)",
  // The break is in a then clause, and crosses the outer try.
  "(while true do try try recover iso X end then "
    "if cond() then break @ end end then later() end "
    "else recover iso X end end)",
  // The break is in a repeat else clause whose condition is unreachable, and
  // crosses the outer try.
  "(while true do try repeat break until true else break @ end "
    "then later() end else recover iso X end end)"
};

// Each `@` is the last thing evaluated before the value is used.
static const char* const last[] =
{
  "(try error else @ end)",
  "(try if cond() then error end; @ else recover iso X end end)",
  "(while cond() do recover iso X end else @ end)",
  "(for i in I do recover iso X end else @ end)",
  "(while true do later(); break @ else recover iso X end end)",
  "(repeat later(); break @ until true end)",
  "(while true do while cond() do recover iso X end else break @ end "
    "else recover iso X end end)",
  "(while true do "
    "try recover iso X end then if cond() then break @ end end "
    "else recover iso X end end)",
  "(if cond() then @ else @ end)",
  "(match U8(1) | 0 => @ else @ end)",
  "(try while true do if cond() then error end; break @ "
    "else recover iso X end end else recover iso X end end)"
};

TEST_F(LaterCodeAliasTest, HeldIsoIsTag)
{
  for(const char* place : held)
  {
    SCOPED_TRACE(place);
    std::string src = program("", fill(place, "_iso") + ".n = 5");
    DO(fails(src, "can't read a field through X iso!",
      "left side must be something that can be assigned to"));
  }
}

TEST_F(LaterCodeAliasTest, HeldTrnIsBox)
{
  for(const char* place : held)
  {
    SCOPED_TRACE(place);
    std::string value = fill(place, "_trn");
    std::string read = program("", "let n = " + value + ".n");
    DO(compiles(read));

    std::string write = program("", value + ".n = 5");
    DO(fails(write, "left side is immutable"));
  }
}

TEST_F(LaterCodeAliasTest, HeldEphemeralStaysEphemeral)
{
  for(const char* place : held)
  {
    SCOPED_TRACE(place);
    std::string src = program("", "let x: X iso = " +
      fill(place, "(_iso = recover iso X end)"));
    DO(compiles(src));
  }
}

TEST_F(LaterCodeAliasTest, HeldRefAndValAreUnchanged)
{
  for(const char* place : held)
  {
    SCOPED_TRACE(place);
    std::string ref_src = program("", fill(place, "_ref") + ".n = 5");
    DO(compiles(ref_src));

    std::string val_src = program("",
      "let x: (X val | X iso) = " + fill(place, "_val"));
    DO(compiles(val_src));
  }
}

TEST_F(LaterCodeAliasTest, LastValueIsNotAliased)
{
  for(const char* place : last)
  {
    SCOPED_TRACE(place);
    std::string iso_src = program("", fill(place, "_iso") + ".n = 5");
    DO(compiles(iso_src));

    std::string trn_src = program("", fill(place, "_trn") + ".n = 5");
    DO(compiles(trn_src));
  }
}

TEST_F(LaterCodeAliasTest, ReturnedValueIsAliasedWhenCodeRunsAfterIt)
{
  const char* const bodies[] =
  {
    "if cond() then try return @ then later() end end",
    "if cond() then try error else return @ then later() end end",
    "with d = D do if cond() then return @ end end",
    "while true do try return @ then later() end end",
    "if cond() then try (try return @ end) then later() end end",
    // An iftype's value gets the type that the method returns.
    "if cond() then try return iftype A <: X then @ else @ end "
      "then later() end end",
    "if cond() then try return "
      "iftype A <: X then @ else recover iso X end end then later() end end",
    "if cond() then try return "
      "iftype A <: X then recover iso X end else @ end then later() end end",
    "if cond() then try return iftype A <: X then recover iso X end "
      "elseif A <: D then recover iso X end else @ end then later() end end",
    "if cond() then try return iftype A <: X then "
      "iftype A <: X box then @ else recover iso X end end "
      "else recover iso X end end then later() end end",
    "try repeat None until if cond() then return @ end; true end "
      "then later() end",
    "try repeat if cond() then continue end; break "
      "until if cond() then return @ end; true end then later() end",
    "with d = D do repeat None until if cond() then return @ end; true end end",
    "repeat break until if cond() then try return @ then later() end end; "
      "true end",
    "repeat break until if cond() then with d = D do return @ end end; "
      "true end",
    "try repeat break until if cond() then try return @ then later() end end; "
      "true end then later() end",
    "if cond() then try repeat return @ until true end then later() end end",
    "if cond() then try repeat break until true else return @ end "
      "then later() end end"
  };

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    std::string iso_src = program("  fun ref f[A](a: A): X iso =>\n    " +
      fill(body, "_iso") + "\n    recover iso X end\n", "None");
    DO(fails(iso_src, "returned value isn't the return type"));

    std::string trn_src = program("  fun ref f[A](a: A): X trn =>\n    " +
      fill(body, "_trn") + "\n    recover iso X end\n", "None");
    DO(fails(trn_src, "returned value isn't the return type"));

    std::string ephemeral = program("  fun ref f[A](a: A): X iso^ =>\n    " +
      fill(body, "(_iso = recover iso X end)") +
      "\n    recover iso X end\n", "None");
    DO(compiles(ephemeral));
  }
}

TEST_F(LaterCodeAliasTest, ReturnedValueIsNotAliasedWhenNoCodeRunsAfterIt)
{
  const char* const bodies[] =
  {
    "if cond() then return _iso end",
    "while cond() do return _iso end",
    "repeat if cond() then return _iso end until true end",
    "if cond() then try return _iso else None end end",
    "try repeat break until if cond() then return _iso end; true end "
      "then later() end",
    "try error else repeat break until if cond() then return _iso end; "
      "true end then later() end",
    "with d = D do repeat break until if cond() then return _iso end; "
      "true end end",
    "if cond() then try repeat return recover iso X end "
      "until if cond() then return _iso end; true end then later() end end",
    "try repeat error until if cond() then return _iso end; true end "
      "else None then later() end",
    "try repeat break until repeat if cond() then break end "
      "until if cond() then return _iso end; true end; true end "
      "then later() end",
    "try repeat break until if cond() then try error else return _iso end end; "
      "true end then later() end",
    "try repeat match cond() | true => break | false => break end "
      "until if cond() then return _iso end; true end then later() end",
    "try repeat break until if cond() then "
      "try None then if cond() then return _iso end end end; true end "
      "then later() end"
  };

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    std::string src = program(std::string("  fun ref f(): X iso =>\n    ") +
      body + "\n    recover iso X end\n", "None");
    DO(compiles(src));
  }
}

TEST_F(LaterCodeAliasTest, ReturnedLocalIsConsumed)
{
  const char* const bodies[] =
  {
    "try x then later() end",
    "with d = D do x end",
    "if cond() then try return x then later() end end; recover iso X end",
  };

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    std::string src = program(
      std::string("  fun ref f(x: X iso): X iso^ =>\n    ") + body + "\n",
      "None");
    DO(compiles(src));
  }
}

TEST_F(LaterCodeAliasTest, ValueWithALiteralIsAliased)
{
  // The literal has no type until the method's result type gives it one.
  const char* const bodies[] =
  {
    "try (if cond() then @ else 5 end) then later() end",
    "try @ else 5 then later() end",
    "with d = D do (if cond() then @ else 5 end) end",
    "while cond() do (if cond() then @ else 5 end) else 6 end",
    "while true do try break (if cond() then @ else 5 end) then later() end "
      "else 6 end",
    "repeat (if cond() then @ else 5 end) until cond() end"
  };

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    std::string held_src = program("  fun ref f(): (X iso | U8) =>\n    " +
      fill(body, "_iso") + "\n", "None");
    DO(fails(held_src, "function body isn't the result type"));

    std::string ephemeral = program("  fun ref f(): (X iso^ | U8) =>\n    " +
      fill(body, "(_iso = recover iso X end)") + "\n", "None");
    DO(compiles(ephemeral));
  }

  std::string returned = program(
    "  fun ref f(): (X iso | U8) =>\n"
    "    if cond() then\n"
    "      try return if cond() then _iso else 5 end then later() end\n"
    "    end\n"
    "    6\n", "None");
  DO(fails(returned, "returned value isn't the return type"));
}

TEST_F(LaterCodeAliasTest, TupleWithALiteralIsAliased)
{
  // The tuple has no type until its literal gets one from the method's result.
  const char* const bodies[] =
  {
    "try (5, @) then later() end",
    "try error else (5, @) then later() end",
    "try (None; (5, @)) then later() end",
    "with d = D do (5, @) end",
    "repeat (5, @) until cond() end",
    "while cond() do (5, @) else (6, recover iso X end) end",
    "for i in I do (5, @) else (6, recover iso X end) end",
    "while true do try break (5, @) then later() end "
      "else (6, recover iso X end) end",
    "while true do with d = D do break (5, @) end "
      "else (6, recover iso X end) end",
    "try (if cond() then (5, @) else (6, recover iso X end) end) "
      "then later() end",
    "if cond() then (6, recover iso X end) else try (5, @) then later() end end"
  };

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    std::string held_src = program("  fun ref f(): (U8, X iso) =>\n    " +
      fill(body, "_iso") + "\n", "None");
    DO(fails(held_src, "function body isn't the result type"));

    std::string held_trn = program("  fun ref f(): (U8, X trn) =>\n    " +
      fill(body, "_trn") + "\n", "None");
    DO(fails(held_trn, "function body isn't the result type"));

    std::string ephemeral = program("  fun ref f(): (U8, X iso^) =>\n    " +
      fill(body, "(_iso = recover iso X end)") + "\n", "None");
    DO(compiles(ephemeral));
  }

  std::string returned = program(
    "  fun ref f(): (U8, X iso) =>\n"
    "    if cond() then try return (5, _iso) then later() end end\n"
    "    (6, recover iso X end)\n", "None");
  DO(fails(returned, "returned value isn't the return type"));

  const char* const last_bodies[] =
  {
    "try error else (5, _iso) end",
    "while cond() do (6, recover iso X end) else (5, _iso) end",
    "if cond() then (5, _iso) else (6, _iso) end"
  };

  for(const char* body : last_bodies)
  {
    SCOPED_TRACE(body);
    DO(compiles(program(std::string("  fun ref f(): (U8, X iso) =>\n    ") +
      body + "\n", "None")));
  }
}

TEST_F(LaterCodeAliasTest, UnionsAndTypeAliasesAreAliased)
{
  const char* const types[] = {"(X iso | None)", "Named", "(Named | U8)"};

  for(const char* type : types)
  {
    SCOPED_TRACE(type);
    std::string methods = std::string("  fun ref get(): ") + type +
      " => None\n  fun ref f(): " + type + " =>\n    ";
    std::string named = "type Named is (X iso | None)\n";

    std::string last_src = named + program(methods + "get()\n", "None");
    DO(compiles(last_src));

    std::string held_src = named +
      program(methods + "try get() then later() end\n", "None");
    DO(fails(held_src, "function body isn't the result type"));
  }
}

TEST_F(LaterCodeAliasTest, TupleElementsAreAliased)
{
  std::string src = program("",
    "(try (U8(1), _iso) then later() end)._2.n = 5");
  DO(fails(src, "can't read a field through X iso!",
    "left side must be something that can be assigned to"));
}

TEST_F(LaterCodeAliasTest, TypeParameterIsAliased)
{
  const char* text =
    "interface ref It[A]\n"
    "  fun ref has_next(): Bool\n"
    "  fun ref next(): A ?\n"
    "class Last[A]\n"
    "  let _it: It[A]\n"
    "  new create(it: It[A]) => _it = it\n"
    "  fun ref last(): @ ? =>\n"
    "    while _it.has_next() do _it.next()? else error end\n";

  std::string whole = fill(text, "A");
  DO(fails(whole, "function body isn't the result type"));

  std::string aliased = fill(text, "A!");
  DO(compiles(aliased));
}
