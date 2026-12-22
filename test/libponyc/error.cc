#include <gtest/gtest.h>
#include <platform.h>

#include <ast/error.h>
#include <ast/source.h>

#include "util.h"

#include <functional>
#include <string>

// Immediate mode (`--immerr`) prints each error when the compiler reports it.
// Buffered mode prints them all at the end. Both print the same text.

namespace
{
  typedef std::function<void(errors_t*)> report_t;

  // What `report` prints to stderr, in immediate or buffered mode.
  std::string printed(bool immediate, const report_t& report)
  {
    errors_t* errors = errors_alloc();
    errors_set_immediate(errors, immediate);

    testing::internal::CaptureStderr();
    report(errors);
    errors_print(errors);
    std::string text = testing::internal::GetCapturedStderr();

    errors_free(errors);
    return text;
  }
}

TEST(ErrorTest, ContinuationPrintsTheSameInBothModes)
{
  report_t report = [](errors_t* errors)
  {
    errorf(errors, "a.pony", "first");
    errorf_continue(errors, "b.pony", "second");
  };

  const char* expect =
    "Error:\n"
    "a.pony: first\n"
    "    Info:\n"
    "    b.pony: second\n";

  ASSERT_EQ(expect, printed(false, report));
  ASSERT_EQ(expect, printed(true, report));
}

TEST(ErrorTest, TwoContinuationsHaveOneInfoLine)
{
  report_t report = [](errors_t* errors)
  {
    errorf(errors, "a.pony", "first");
    errorf_continue(errors, "b.pony", "second");
    errorf_continue(errors, "c.pony", "third");
  };

  const char* expect =
    "Error:\n"
    "a.pony: first\n"
    "    Info:\n"
    "    b.pony: second\n"
    "    c.pony: third\n";

  ASSERT_EQ(expect, printed(false, report));
  ASSERT_EQ(expect, printed(true, report));
}

TEST(ErrorTest, ContinuationWithAPositionPrintsTheSameInBothModes)
{
  report_t report = [](errors_t* errors)
  {
    errorf_at(errors, "a.c", 3, 7, "first");
    errorf_at_continue(errors, "a.h", 10, 2, "expanded from here");
  };

  const char* expect =
    "Error:\n"
    "a.c:3:7: first\n"
    "    Info:\n"
    "    a.h:10:2: expanded from here\n";

  ASSERT_EQ(expect, printed(false, report));
  ASSERT_EQ(expect, printed(true, report));
}

TEST(ErrorTest, ContinuationWithASourcePrintsTheSameInBothModes)
{
  // The shape of an error from the compiler: a file, a position, the source
  // line and a caret, for the error and for the line that continues it.
  source_t* source = source_open_string("let x = 1\nlet x = 2\n");
  source->file = "a.pony";

  report_t report = [source](errors_t* errors)
  {
    error(errors, source, 2, 5, "can't reuse name '%s'", "x");
    error_continue(errors, source, 1, 5, "previous use of '%s'", "x");
  };

  std::string buffered = printed(false, report);
  std::string immediate = printed(true, report);
  source->file = NULL;
  source_close(source);

  const char* expect =
    "Error:\n"
    "a.pony:2:5: can't reuse name 'x'\n"
    "let x = 2\n"
    "    ^\n"
    "    Info:\n"
    "    a.pony:1:5: previous use of 'x'\n"
    "    let x = 1\n"
    "        ^\n";

  ASSERT_EQ(expect, buffered);
  ASSERT_EQ(expect, immediate);
}

TEST(ErrorTest, ContinuationWithNoErrorIsAnErrorInBothModes)
{
  report_t report = [](errors_t* errors)
  {
    errorf_continue(errors, "a.pony", "alone");
  };

  const char* expect =
    "Error:\n"
    "a.pony: alone\n";

  ASSERT_EQ(expect, printed(false, report));
  ASSERT_EQ(expect, printed(true, report));
}

TEST(ErrorTest, ContinuationAfterAReportedFramePrintsTheSameInBothModes)
{
  report_t report = [](errors_t* errors)
  {
    errorframe_t frame = NULL;
    // A line with no file has no indent.
    errorframe(&frame, NULL, 0, 0, "first");
    errorframe(&frame, NULL, 0, 0, "second");
    errorframe_report(&frame, errors);
    errorf_continue(errors, "c.pony", "third");
  };

  const char* expect =
    "Error:\n"
    "first\n"
    "    Info:\n"
    "second\n"
    "    c.pony: third\n";

  ASSERT_EQ(expect, printed(false, report));
  ASSERT_EQ(expect, printed(true, report));
}

TEST(ErrorTest, ContinuationGoesToTheLastErrorInBothModes)
{
  report_t report = [](errors_t* errors)
  {
    errorf(errors, "a.pony", "first");
    errorf_continue(errors, "a.pony", "about the first");
    errorf(errors, "b.pony", "second");
    errorf_continue(errors, "b.pony", "about the second");
  };

  const char* expect =
    "Error:\n"
    "a.pony: first\n"
    "    Info:\n"
    "    a.pony: about the first\n"
    "Error:\n"
    "b.pony: second\n"
    "    Info:\n"
    "    b.pony: about the second\n";

  ASSERT_EQ(expect, printed(false, report));
  ASSERT_EQ(expect, printed(true, report));
}

TEST(ErrorTest, CaretKeepsATabOfTheSourceLine)
{
  source_t* source = source_open_string("\tlet x = 1\n");

  std::string text = printed(false, [source](errors_t* errors)
  {
    error(errors, source, 1, 6, "here");
  });

  source_close(source);
  ASSERT_NE(std::string::npos, text.find("\tlet x = 1\n\t    ^\n"));
}

TEST(ErrorTest, NoCaretPastTheStoredSourceLine)
{
  // An error keeps the first 1023 bytes of its source line.
  std::string line(1500, 'a');
  source_t* source = source_open_string((line + "\n").c_str());

  std::string text = printed(false, [source](errors_t* errors)
  {
    error(errors, source, 1, 1201, "here");
  });

  source_close(source);
  ASSERT_EQ("Error:\nhere\n" + std::string(1023, 'a') + "\n", text);
}

TEST(ErrorTest, CaretJustAfterTheEndOfTheSourceLine)
{
  source_t* source = source_open_string("abc\n");

  std::string text = printed(false, [source](errors_t* errors)
  {
    error(errors, source, 1, 4, "here");
  });

  source_close(source);
  ASSERT_NE(std::string::npos, text.find("abc\n   ^\n"));
}

TEST(ErrorTest, NoCaretTwoPastTheEndOfTheSourceLine)
{
  source_t* source = source_open_string("abc\n");

  std::string text = printed(false, [source](errors_t* errors)
  {
    error(errors, source, 1, 5, "here");
  });

  source_close(source);
  ASSERT_EQ("Error:\nhere\nabc\n", text);
}

TEST(ErrorTest, CaretInTheFirstColumnOfAnEmptySourceLine)
{
  source_t* source = source_open_string("\nabc\n");

  std::string text = printed(false, [source](errors_t* errors)
  {
    error(errors, source, 1, 1, "here");
    error(errors, source, 1, 2, "there");
  });

  source_close(source);
  ASSERT_EQ("Error:\nhere\n\n^\nError:\nthere\n\n", text);
}

TEST(ErrorTest, CaretJustAfterTheStoredPartOfALongSourceLine)
{
  // The stored part of a long line and a whole line look the same, so the
  // column after the stored part gets a caret too.
  std::string line(1500, 'a');
  source_t* source = source_open_string((line + "\n").c_str());

  std::string text = printed(false, [source](errors_t* errors)
  {
    error(errors, source, 1, 1024, "here");
  });

  source_close(source);
  ASSERT_EQ("Error:\nhere\n" + std::string(1023, 'a') + "\n" +
    std::string(1023, ' ') + "^\n", text);
}

TEST(ErrorTest, NoCaretInAContinuationPastItsSourceLineInBothModes)
{
  source_t* source = source_open_string("abc\n");

  report_t report = [source](errors_t* errors)
  {
    errorf(errors, "a.pony", "first");
    error_continue(errors, source, 1, 9, "second");
  };

  std::string buffered = printed(false, report);
  std::string immediate = printed(true, report);
  source_close(source);

  const char* expect =
    "Error:\n"
    "a.pony: first\n"
    "    Info:\n"
    "second\n"
    "    abc\n";

  ASSERT_EQ(expect, buffered);
  ASSERT_EQ(expect, immediate);
}

TEST(ErrorTest, NoCaretAfterANulByteInTheSourceLine)
{
  // The stored source line ends at the NUL byte.
  source_t* source = source_open_string("let s = \"a?b\"; nope\n");
  source->m[10] = '\0';

  std::string text = printed(false, [source](errors_t* errors)
  {
    error(errors, source, 1, 17, "here");
  });

  source_close(source);
  ASSERT_EQ("Error:\nhere\nlet s = \"a\n", text);
}

TEST(ErrorTest, CaretAtPositionZeroIsInTheFirstColumn)
{
  source_t* source = source_open_string("let x = 1\n");

  std::string text = printed(false, [source](errors_t* errors)
  {
    error(errors, source, 1, 0, "here");
  });

  source_close(source);
  ASSERT_NE(std::string::npos, text.find("let x = 1\n^\n"));
}

TEST(ErrorTest, InheritedMethodNotePrintsTheSameInBothModes)
{
  // "first" is reported before the hold, so it gets no note. "third" has a
  // frame before its note and one after it.
  report_t report = [](errors_t* errors)
  {
    errorf(errors, "a.pony", "first");
    errors_hold(errors);
    errorf_continue(errors, "b.pony", "more on first");
    errorf(errors, "c.pony", "second");
    errorf(errors, "d.pony", "third");
    errorf_continue(errors, "e.pony", "more on third");
    errors_add_provided_note(errors, NULL, 0, 0, "%s", "the note");
    errors_release(errors);
    errorf_continue(errors, "f.pony", "still more on third");
    errorf(errors, "g.pony", "fourth");
  };

  const char* expect =
    "Error:\n"
    "a.pony: first\n"
    "    Info:\n"
    "    b.pony: more on first\n"
    "Error:\n"
    "c.pony: second\n"
    "    Info:\n"
    "the note\n"
    "Error:\n"
    "d.pony: third\n"
    "    Info:\n"
    "    e.pony: more on third\n"
    "the note\n"
    "    f.pony: still more on third\n"
    "Error:\n"
    "g.pony: fourth\n";

  ASSERT_EQ(expect, printed(false, report));
  ASSERT_EQ(expect, printed(true, report));
}

TEST(ErrorTest, HoldBeforeTheFirstErrorPrintsTheSameInBothModes)
{
  report_t report = [](errors_t* errors)
  {
    errors_hold(errors);
    ASSERT_FALSE(errors_any_held(errors));
    errors_release(errors);

    errors_hold(errors);
    errorf(errors, "a.pony", "first");
    ASSERT_TRUE(errors_any_held(errors));
    errors_add_provided_note(errors, NULL, 0, 0, "%s", "the note");
    errors_release(errors);

    errors_hold(errors);
    ASSERT_FALSE(errors_any_held(errors));
    errors_release(errors);
  };

  const char* expect =
    "Error:\n"
    "a.pony: first\n"
    "    Info:\n"
    "the note\n";

  ASSERT_EQ(expect, printed(false, report));
  ASSERT_EQ(expect, printed(true, report));
}
