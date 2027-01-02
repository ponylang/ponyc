#ifndef ERROR_H
#define ERROR_H

#include "source.h"
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>

#include <platform.h>

PONY_EXTERN_C_BEGIN

/** Errors may be reported individually using error and ast_error:
 *
 *   error(errors, source, line, pos, "That went wrong");
 *
 *   ast_error(errors, ast, "This also went wrong");
 *
 * Errors may get additional info using error_continue and ast_error_continue:
 *
 *   error(errors, source, line, pos, "that went wrong");
 *   error_continue(errors, source, line, pos, "it should match this here");
 *
 *   ast_error(errors, ast, "this also went wrong");
 *   ast_error_continue(errors, ast2, "and it should match this here");
 *
 * These error and info units may also be carried around as explicit frames,
 * then later reported explicitly.
 *
 *   errorframe_t frame = NULL;
 *   ast_error_frame(&frame, ast, "that went wrong");
 *   ast_error_frame(&frame, ast2, "it should match here");
 *   errorframe_report(&frame, errors);
 */

typedef struct errors_t errors_t;

/// Whether the compiler copied the code that an error is in to several places.
/// An error in such code that repeats one in another copy isn't reported.
typedef enum
{
  /// The code isn't copied.
  COPY_NONE,

  /// Two errors at the same position with the same text are one mistake, even
  /// if the lines after the first differ. In a field initialiser, those can
  /// differ when a constructor's guard narrows a type parameter.
  COPY_SAME,

  /// A variable can have another type in each copy, as in the body of
  /// `| let a: U8 | let a: String =>`, and then each type can be a mistake of
  /// its own. So an error repeats another only if the lines that it has when
  /// it is reported are also the same as the first lines of the other, with the
  /// same positions. Lines that are added later, such as with error_continue,
  /// aren't compared.
  COPY_RETYPED
} copy_kind_t;

// _ErrorMsg (tools/lib/ponylang/pony_compiler/pony_compiler/errors.pony)
// copies this layout field for field. If the two differ, the Pony tools read
// the wrong fields of each error.
typedef struct errormsg_t
{
  const char* file;
  size_t line;
  size_t pos;
  const char* msg;
  const char* source;
  struct errormsg_t* frame;
  struct errormsg_t* next;
  uint8_t copy_kind; // A copy_kind_t.
} errormsg_t;

typedef errormsg_t* errorframe_t;


/// Allocate an empty errors collection.
errors_t* errors_alloc();

/// Free an errors collection allocated with errors_alloc.
/// Also frees all individual contained error objects.
void errors_free(errors_t* errors);

/// Return the first of the stored errors.
errormsg_t* errors_get_first(errors_t* errors);

/// Get the number of errors reported so far. This includes errors that weren't
/// stored because another copy of the same code had them (errorv_in_copy).
size_t errors_get_count(errors_t* errors);

/// Configure whether errors are printed when they are reported, instead of by
/// errors_print. Set it before the first error is reported.
void errors_set_immediate(errors_t* errors, bool immediate);

/// Until errors_release, don't print the errors that are reported, so that the
/// caller can add to them. Until then, an error can only repeat one that was
/// reported since errors_hold. Holds don't nest.
void errors_hold(errors_t* errors);

/// Whether an error has been stored since errors_hold. One that repeats an
/// error in another copy of the same code isn't. See errorv_in_copy.
bool errors_any_held(errors_t* errors);

/// End the hold that errors_hold started. In immediate mode, print the errors
/// reported since then.
void errors_release(errors_t* errors);

/// Configure the stream to which errors will be printed (stderr by default).
void errors_set_output_stream(errors_t* errors, FILE* fp);

/// Print the collected errors (unless they were set to print immediately).
void errors_print(errors_t* errors);

/// Emit a new error with a location and printf-style va_list.
void errorv(errors_t* errors, source_t* source, size_t line, size_t pos,
  const char* fmt, va_list ap);

/// As errorv, for code that the compiler may have copied to several places. If
/// another copy already had the same error, as `copy_kind` defines it (see
/// copy_kind_t), it isn't stored or printed again, and neither are the lines
/// that continue it.
void errorv_in_copy(errors_t* errors, copy_kind_t copy_kind, source_t* source,
  size_t line, size_t pos, const char* fmt, va_list ap);

/// Emit a new error with a location and printf-style var args.
void error(errors_t* errors, source_t* source, size_t line, size_t pos,
  const char* fmt, ...) __attribute__((format(printf, 5, 6)));

/// Add to the latest error with a new location and printf-style va_list.
void errorv_continue(errors_t* errors, source_t* source, size_t line,
  size_t pos, const char* fmt, va_list ap);

/// As errorv_continue, for a location in code that the compiler may have copied
/// to several places. If another copy already added the same text for the same
/// position to the latest error, it isn't added again.
void errorv_continue_in_copy(errors_t* errors, copy_kind_t copy_kind,
  source_t* source, size_t line, size_t pos, const char* fmt, va_list ap);

/// Add to the latest error with a new location and printf-style var args.
void error_continue(errors_t* errors, source_t* source, size_t line, size_t pos,
  const char* fmt, ...) __attribute__((format(printf, 5, 6)));

/// Create or add to the given frame a new location and printf-style va_list.
void errorframev(errorframe_t* frame, source_t* source, size_t line,
  size_t pos, const char* fmt, va_list ap);

/// As errorframev, for a location in code that the compiler may have copied to
/// several places. See errorv_in_copy.
void errorframev_in_copy(errorframe_t* frame, copy_kind_t copy_kind,
  source_t* source, size_t line, size_t pos, const char* fmt, va_list ap);

/// Create or add to the given frame a new location and printf-style va_list.
void errorframe(errorframe_t* frame, source_t* source, size_t line, size_t pos,
  const char* fmt, ...) __attribute__((format(printf, 5, 6)));

/// Emit a new error with a filename, a line and position within it, and
/// printf-style var args. For errors in files ponyc has no source_t for
/// (e.g. C shim diagnostics); prints as "file:line:pos: msg" like errors
/// with a source, but with no source-line excerpt.
void errorf_at(errors_t* errors, const char* file, size_t line, size_t pos,
  const char* fmt, ...) __attribute__((format(printf, 5, 6)));

/// Add to the latest error with a filename, line and position, and
/// printf-style var args.
void errorf_at_continue(errors_t* errors, const char* file, size_t line,
  size_t pos, const char* fmt, ...) __attribute__((format(printf, 5, 6)));

/// Emit a new error with a filename and printf-style va_list.
void errorfv(errors_t* errors, const char* file, const char* fmt, va_list ap);

/// Emit a new error with a filename and printf-style var args.
void errorf(errors_t* errors, const char* file, const char* fmt,
  ...) __attribute__((format(printf, 3, 4)));

/// Add to the latest error with a new filename and printf-style var args.
void errorfv_continue(errors_t* errors, const char* file, const char* fmt,
  va_list ap);

/// Add to the latest error with a new filename and printf-style var args.
void errorf_continue(errors_t* errors, const char* file, const char* fmt,
  ...) __attribute__((format(printf, 3, 4)));

/// Append the errors in the second frame (if any) to the first frame.
/// The second frame is left empty.
void errorframe_append(errorframe_t* first, errorframe_t* second);

/// The end of the given frame. This is a frame too, with the errors that are
/// added to the given frame after this call. Don't use it after an error that
/// was in the given frame before the call is removed.
errorframe_t* errorframe_end(errorframe_t* frame);

/// Report all errors (if any) in the given frame.
/// The frame is left empty.
void errorframe_report(errorframe_t* frame, errors_t* errors);

/// As errorframe_report, but in copied code the error is a repeat only if all its
/// lines are the same, as for COPY_RETYPED. Use it when the first line doesn't
/// say which type the error is about, and a later one does.
void errorframe_report_distinct(errorframe_t* frame, errors_t* errors);

/// Discard any errors in the given frame.
/// The frame is left empty.
void errorframe_discard(errorframe_t* frame);

/// When `accepted`, discard any errors in the given frame, leaving it empty.
/// Returns `accepted`.
bool errorframe_discard_if(bool accepted, errorframe_t* frame);

/// Whether the given frame has a message whose text is `msg`.
bool errorframe_contains(errorframe_t* frame, const char* msg);

/// Remove from the given frame each message whose text is `msg`.
void errorframe_remove(errorframe_t* frame, const char* msg);

/* The words that make a message the note on an error found in a provided
 * method because of the type that provides it: "in method 'f' inherited by C
 * from T". The compiler builds the note from these words and identifies it by
 * them. The full-program runner recognises it by the same words, in `_is_note`
 * in test/full-program-runner/_compile_errors.pony, and requires a test's
 * expected errors to list it. If these words change and those don't, the
 * runner stops requiring the note.
 */
#define PROVIDED_NOTE_START "in method '"
#define PROVIDED_NOTE_INHERITED "' inherited by "

/** Add the note naming the inherited method and the types it was inherited
 * through to each error reported since errors_hold that has no such note yet.
 * Call it between errors_hold and errors_release.
 */
void errors_add_provided_note(errors_t* errors, source_t* source, size_t line,
  size_t pos, const char* fmt, ...);

PONY_EXTERN_C_END

#endif
