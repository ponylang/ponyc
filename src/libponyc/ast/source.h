#ifndef SOURCE_H
#define SOURCE_H

#include <stddef.h>
#include <platform.h>

PONY_EXTERN_C_BEGIN

typedef struct strtable_t strtable_t;

typedef struct source_t
{
  // NULL => from string, not file. _DiagnosticSource
  // (tools/pony-lsp/test/_fileless_diagnostics_tests.pony) reads and sets it as
  // the first field.
  const char* file;
  char* m;
  size_t len;
} source_t;

/** Open the file with the given path.
 * The file path is interned into the given strtab, which must outlive the
 * returned source.
 * Returns the opened source which must be closed later,
 * NULL on failure.
 */
source_t* source_open(const char* file, const char** error_msgp,
  strtable_t* strtab);

/** Create a source based on the given string of code.
 * Intended for testing purposes only.
 * The given string is copied and the original does not need to remain valid
 * beyond this call.
 * Returns the new source which must be closed later.
 */
source_t* source_open_string(const char* source_code);

/** Close the given source.
 * May be called on sources that failed to open.
 */
void source_close(source_t* source);

/** The path of the file, or NULL if the source is from a string. */
const char* source_file(source_t* source);

/** The source text, with a null terminator. The source owns it, so it is valid
 * until source_close.
 */
const char* source_text(source_t* source);

/** The length of the source text without the null terminator. */
size_t source_text_len(source_t* source);

PONY_EXTERN_C_END

#endif
