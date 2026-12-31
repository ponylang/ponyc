#include <gtest/gtest.h>
#include <platform.h>

#include <ast/ast.h>
#include <ast/error.h>
#include <ast/source.h>
#include <ast/token.h>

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

TEST(ErrorTest, AnErrorInCopiedCodeIsReportedOnceInBothModes)
{
  source_t* source = source_open_string("let x = 1\n");
  source->file = "a.pony";
  source_t* other_source = source_open_string("let x = 1\n");
  other_source->file = "b.pony";
  token_t* token = token_new(TK_ID);
  token_set_pos(token, source, 1, 5);
  ast_t* written = ast_token(token);
  token_t* other_token = token_new(TK_ID);
  token_set_pos(other_token, other_source, 1, 5);
  ast_t* other_file = ast_token(other_token);
  ast_set_copy_kind(other_file, COPY_SAME);
  ast_t* copied = ast_dup(written);
  ast_set_copy_kind(copied, COPY_SAME);
  size_t count = 0;

  report_t report = [&](errors_t* errors)
  {
    // An error on `written` is in code that isn't copied. The second
    // "one" of `copied` is in another copy. "two" is at the same place, and
    // `other_file` has the same position in another file.
    ast_error(errors, written, "one");
    ast_error(errors, copied, "one");
    ast_error_continue(errors, copied, "first");
    ast_error(errors, copied, "two");
    ast_error_continue(errors, copied, "second");
    ast_error(errors, copied, "one");
    ast_error_continue(errors, copied, "dropped");
    ast_error(errors, written, "one");
    ast_error_continue(errors, written, "third");
    ast_error(errors, other_file, "one");
    count = errors_get_count(errors);
  };

  std::string buffered = printed(false, report);

  // The count includes the error that isn't reported again, so that a caller
  // can see that something went wrong.
  EXPECT_EQ(6U, count);

  std::string immediate = printed(true, report);
  source->file = NULL;
  other_source->file = NULL;
  ast_free(written);
  ast_free(copied);
  ast_free(other_file);
  source_close(source);
  source_close(other_source);

  std::string code = "let x = 1\n    ^\n";
  std::string info_code = "    let x = 1\n        ^\n";
  std::string one = "Error:\na.pony:1:5: one\n" + code;
  std::string expect =
    one + one + "    Info:\n    a.pony:1:5: first\n" + info_code +
    "Error:\na.pony:1:5: two\n" + code +
    "    Info:\n    a.pony:1:5: second\n" + info_code +
    one + "    Info:\n    a.pony:1:5: third\n" + info_code +
    "Error:\nb.pony:1:5: one\n" + code;

  EXPECT_EQ(expect, buffered);
  EXPECT_EQ(expect, immediate);
}

TEST(ErrorTest, ReportDistinctComparesAllLinesInCopiedCode)
{
  source_t* source = source_open_string("let x = 1\n");
  source->file = "a.pony";
  token_t* token = token_new(TK_ID);
  token_set_pos(token, source, 1, 5);
  ast_t* copied = ast_token(token);
  ast_set_copy_kind(copied, COPY_SAME);
  errors_t* errors = errors_alloc();

  auto report_with = [&](const char* info)
  {
    errorframe_t frame = NULL;
    ast_error_frame(&frame, copied, "one");
    ast_error_frame(&frame, copied, "%s", info);
    errorframe_report_distinct(&frame, errors);
    EXPECT_EQ((errorframe_t)NULL, frame);
  };

  report_with("a");
  report_with("b");
  report_with("a");

  errorframe_t empty = NULL;
  errorframe_report_distinct(&empty, errors);

  errormsg_t* e = errors_get_first(errors);
  ASSERT_NE((errormsg_t*)NULL, e);
  EXPECT_STREQ("a", e->frame->msg);
  ASSERT_NE((errormsg_t*)NULL, e->next);
  EXPECT_STREQ("b", e->next->frame->msg);
  EXPECT_EQ((errormsg_t*)NULL, e->next->next);

  errors_free(errors);
  source->file = NULL;
  ast_free(copied);
  source_close(source);
}

TEST(ErrorTest, AnErrorInRetypedCodeWithOtherFramesIsReportedInBothModes)
{
  source_t* source = source_open_string("let x = 1\n");
  source->file = "a.pony";
  token_t* token = token_new(TK_ID);
  token_set_pos(token, source, 1, 5);
  ast_t* copied = ast_token(token);
  ast_set_copy_kind(copied, COPY_RETYPED);
  size_t count = 0;

  report_t report = [&](errors_t* errors)
  {
    auto report_with = [&](const char* first, const char* second)
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, copied, "one");

      if(first != NULL)
        ast_error_frame(&frame, copied, "%s", first);

      if(second != NULL)
        ast_error_frame(&frame, copied, "%s", second);

      errorframe_report(&frame, errors);
    };

    report_with("a", "b");
    report_with("a", "b");
    report_with("a", "c");

    // More can follow, so these can still be the first error.
    report_with("a", NULL);
    report_with(NULL, NULL);

    report_with("b", NULL);
    report_with("b", "a");
    count = errors_get_count(errors);
  };

  std::string buffered = printed(false, report);
  EXPECT_EQ(7U, count);

  std::string immediate = printed(true, report);
  source->file = NULL;
  ast_free(copied);
  source_close(source);

  auto line = [](std::string indent, std::string text)
  {
    return indent + "a.pony:1:5: " + text + "\n" + indent + "let x = 1\n" +
      indent + "    ^\n";
  };

  std::string one = "Error:\n" + line("", "one") + "    Info:\n";
  std::string a = line("    ", "a");
  std::string b = line("    ", "b");
  std::string c = line("    ", "c");
  std::string expect = one + a + b + one + a + c + one + b + one + b + a;

  EXPECT_EQ(expect, buffered);
  EXPECT_EQ(expect, immediate);
}

TEST(ErrorTest, AnErrorInCopiedCodeIsReportedOnceForEachHoldInBothModes)
{
  source_t* source = source_open_string("let x = 1\n");
  source->file = "a.pony";
  token_t* token = token_new(TK_ID);
  token_set_pos(token, source, 1, 5);
  ast_t* copied = ast_token(token);
  ast_set_copy_kind(copied, COPY_SAME);

  report_t report = [&](errors_t* errors)
  {
    ast_error(errors, copied, "one");

    for(const char* name : {"A", "B"})
    {
      errors_hold(errors);
      ast_error(errors, copied, "one");
      ast_error(errors, copied, "one");
      ast_error(errors, copied, "two");
      EXPECT_TRUE(errors_any_held(errors));
      errors_release(errors);
      errorf_continue(errors, "b.pony", "%s", name);
    }

    ast_error(errors, copied, "one");
  };

  std::string buffered = printed(false, report);
  std::string immediate = printed(true, report);
  source->file = NULL;
  ast_free(copied);
  source_close(source);

  std::string one = "Error:\na.pony:1:5: one\nlet x = 1\n    ^\n";
  std::string two = "Error:\na.pony:1:5: two\nlet x = 1\n    ^\n";
  std::string expect = one +
    one + two + "    Info:\n    b.pony: A\n" +
    one + two + "    Info:\n    b.pony: B\n";

  EXPECT_EQ(expect, buffered);
  EXPECT_EQ(expect, immediate);
}

TEST(ErrorTest, AContinuationInCopiedCodeIsAddedOnceInBothModes)
{
  source_t* source = source_open_string("let x = 1\n");
  source->file = "a.pony";
  token_t* token = token_new(TK_ID);
  token_set_pos(token, source, 1, 5);
  ast_t* written = ast_token(token);
  ast_t* copied = ast_dup(written);
  ast_set_copy_kind(copied, COPY_SAME);

  report_t report = [&](errors_t* errors)
  {
    ast_error(errors, written, "one");
    ast_error_continue(errors, copied, "first");
    ast_error_continue(errors, copied, "second");
    ast_error_continue(errors, copied, "first");
    ast_error_continue(errors, written, "first");
    ast_error_continue(errors, written, "first");

    // Another error can have the same line.
    ast_error(errors, written, "two");
    ast_error_continue(errors, written, "first");
    ast_error_continue(errors, copied, "first");
  };

  std::string buffered = printed(false, report);
  std::string immediate = printed(true, report);
  source->file = NULL;
  ast_free(written);
  ast_free(copied);
  source_close(source);

  auto line = [](std::string indent, std::string text)
  {
    return indent + "a.pony:1:5: " + text + "\n" + indent + "let x = 1\n" +
      indent + "    ^\n";
  };

  std::string first = line("    ", "first");
  std::string expect =
    "Error:\n" + line("", "one") + "    Info:\n" +
    first + line("    ", "second") + first + first +
    "Error:\n" + line("", "two") + "    Info:\n" + first + first;

  EXPECT_EQ(expect, buffered);
  EXPECT_EQ(expect, immediate);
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
