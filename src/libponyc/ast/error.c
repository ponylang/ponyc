#include "error.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define LINE_LEN 1024

// Error messages own their strings. Each is a private pool-allocated copy freed
// in error_free, so an error's strings live exactly as long as the error does
// and are reclaimed with the errors collection (at pass_opt_done). Error text is
// only ever printed, never interned or pointer-compared, so it deliberately does
// not go through the interned-string table.
static const char* error_strdup(const char* s)
{
  if(s == NULL)
    return NULL;

  size_t size = strlen(s) + 1;
  char* dst = (char*)ponyint_pool_alloc_size(size);
  memcpy(dst, s, size);
  return dst;
}

static void error_strfree(const char* s)
{
  if(s == NULL)
    return;

  // s was allocated NUL-terminated by error_strdup, so strlen + 1 recovers the
  // exact size class it was allocated with.
  ponyint_pool_free_size(strlen(s) + 1, (void*)s);
}


typedef struct errors_t
{
  errormsg_t* head;
  errormsg_t* tail;
  size_t count;
  bool immediate_report;
  // Whether the last error reported was one that another copy of the same code
  // already had, so it isn't stored.
  bool repeated;
  // Between errors_hold and errors_release. `before_held` is the last error
  // reported before errors_hold, or NULL if there was none.
  bool held;
  errormsg_t* before_held;
  FILE* output_stream;
} errors_t;


errormsg_t* error_alloc()
{
  errormsg_t* e = POOL_ALLOC(errormsg_t);
  memset(e, 0, sizeof(errormsg_t));
  return e;
}

static void error_free(errormsg_t* e)
{
  while(e != NULL)
  {
    errormsg_t* next = e->frame;
    error_strfree(e->file);
    error_strfree(e->msg);
    error_strfree(e->source);
    POOL_FREE(errormsg_t, e);
    e = next;
  }
}

errors_t* errors_alloc()
{
  errors_t* errors = POOL_ALLOC(errors_t);
  memset(errors, 0, sizeof(errors_t));
  errors->output_stream = stderr;
  return errors;
}

void errors_free(errors_t* errors)
{
  errormsg_t* e = errors->head;

  while(e != NULL)
  {
    errormsg_t* next = e->next;
    error_free(e);
    e = next;
  }

  POOL_FREE(errors_t, errors);
}

errormsg_t* errors_get_first(errors_t* errors)
{
  return errors->head;
}

size_t errors_get_count(errors_t* errors)
{
  return errors->count;
}

void errors_set_immediate(errors_t* errors, bool immediate)
{
  errors->immediate_report = immediate;
}

void errors_set_output_stream(errors_t* errors, FILE* fp)
{
  errors->output_stream = fp;
}

static void error_print_msg(errormsg_t* e, FILE* fp, const char* indent)
{
  if(e->file != NULL)
  {
    fprintf(fp, "%s%s:", indent, e->file);

    if(e->line != 0)
    {
      fprintf(fp, __zu ":" __zu ": ", e->line, e->pos);
    }
    else {
      fprintf(fp, " ");
    }
  }

  fprintf(fp, "%s\n", e->msg);

  if(e->source != NULL)
  {
    fprintf(fp, "%s%s\n", indent, e->source);

    // The stored source line can end before the position: make_errorv keeps
    // only the start of a long line, and a NUL byte ends the stored line. A
    // caret can point at the column after the last stored byte, where a line
    // ends, but no further: the text there isn't shown.
    if(e->pos > (strlen(e->source) + 1))
      return;

    fprintf(fp, "%s", indent);

    for(size_t i = 0; (i + 1) < e->pos; i++)
    {
      if(e->source[i] == '\t')
        fprintf(fp, "\t");
      else
        fprintf(fp, " ");
    }

    fprintf(fp, "^\n");
  }
}

// Print a frame that continues an error, after the "Info:" header if `header`.
static void error_print_frame(errormsg_t* ef, bool header, FILE* fp)
{
  if(header)
    fprintf(fp, "    Info:\n");

  error_print_msg(ef, fp, "    ");
}

static void error_print(errormsg_t* e, FILE* fp)
{
  fprintf(fp, "Error:\n");
  error_print_msg(e, fp, "");

  for(errormsg_t* ef = e->frame; ef != NULL; ef = ef->frame)
    error_print_frame(ef, ef == e->frame, fp);
}

static bool same_text(const char* a, const char* b)
{
  return ((a == NULL) || (b == NULL)) ? (a == b) : (strcmp(a, b) == 0);
}

// Whether `a` and `b` are at the same position and have the same text. Ignores
// their frames.
static bool same_msg(errormsg_t* a, errormsg_t* b)
{
  return (a->line == b->line) && (a->pos == b->pos) &&
    same_text(a->file, b->file) && same_text(a->msg, b->msg);
}

// As same_msg, for two that both are in copied code.
static bool same_in_copies(errormsg_t* a, errormsg_t* b)
{
  return (a->copy_kind != COPY_NONE) && (b->copy_kind != COPY_NONE) &&
    same_msg(a, b);
}

// Whether the frames of `e` are the same as the first ones of `earlier`. `e` is
// a new error, so it can still get more.
static bool frames_start_the_same(errormsg_t* e, errormsg_t* earlier)
{
  errormsg_t* p = earlier->frame;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if((p == NULL) || !same_msg(f, p))
      return false;

    p = p->frame;
  }

  return true;
}

// The first error stored since errors_hold, or NULL.
static errormsg_t* first_held(errors_t* errors)
{
  pony_assert(errors->held);
  return (errors->before_held != NULL) ?
    errors->before_held->next : errors->head;
}

// Whether another copy of the code that `e` is in already had the same error.
// During a hold, only the errors since errors_hold count. The caller adds a
// line to each of those, such as which type inherits the code, so an error
// from before the hold isn't the same one.
static bool is_repeated(errors_t* errors, errormsg_t* e)
{
  if(e->copy_kind == COPY_NONE)
    return false;

  errormsg_t* first = errors->held ? first_held(errors) : errors->head;

  for(errormsg_t* p = first; p != NULL; p = p->next)
  {
    if(same_in_copies(e, p) &&
      ((e->copy_kind == COPY_SAME) || frames_start_the_same(e, p)))
      return true;
  }

  return false;
}

static void errors_push(errors_t* errors, errormsg_t* e)
{
  errors->count++;
  errors->repeated = is_repeated(errors, e);

  if(errors->repeated)
  {
    error_free(e);
    return;
  }

  if(errors->immediate_report && !errors->held)
    error_print(e, errors->output_stream);

  if(errors->head == NULL)
  {
    errors->head = e;
    errors->tail = e;
  } else {
    errors->tail->next = e;
    errors->tail = e;
  }

  e->next = NULL;
}

// Appends to the tail of the frame chain. Walks p->frame to find the
// tail on each call — O(N) per append, so callers building large frame
// chains in a loop see O(N^2) overall. Cap the chain length where the
// loop count is unbounded (e.g., per-alias fan-out in legality errors).
static void append_to_frame(errorframe_t* frame, errormsg_t* e)
{
  pony_assert(frame != NULL);

  if(*frame == NULL)
  {
    *frame = e;
  }
  else
  {
    errormsg_t* p = *frame;
    while(p->frame != NULL)
      p = p->frame;

    p->frame = e;
  }
}

// Add `e` to the last error as a frame that continues it, unless another copy
// of the code that `e` is in already added the same one. With no error to
// continue, `e` is an error itself. In immediate mode, if the last error is
// already printed, print the frame now.
static void errors_continue(errors_t* errors, errormsg_t* e)
{
  if(errors->repeated)
  {
    error_free(e);
    return;
  }

  if(errors->tail == NULL)
  {
    errors_push(errors, e);
    return;
  }

  for(errormsg_t* f = errors->tail->frame; f != NULL; f = f->frame)
  {
    if(same_in_copies(e, f))
    {
      error_free(e);
      return;
    }
  }

  bool first = errors->tail->frame == NULL;
  append_to_frame(&errors->tail, e);

  if(errors->immediate_report &&
    (!errors->held || (errors->tail == errors->before_held)))
    error_print_frame(e, first, errors->output_stream);
}

void errors_hold(errors_t* errors)
{
  pony_assert(!errors->held);
  errors->held = true;
  errors->before_held = errors->tail;
}

bool errors_any_held(errors_t* errors)
{
  return first_held(errors) != NULL;
}

void errors_release(errors_t* errors)
{
  pony_assert(errors->held);

  if(errors->immediate_report)
  {
    for(errormsg_t* e = first_held(errors); e != NULL; e = e->next)
      error_print(e, errors->output_stream);
  }

  errors->held = false;
  errors->before_held = NULL;
}

void errors_print(errors_t *errors)
{
  if(errors->immediate_report)
    return;

  errormsg_t* e = errors->head;

  while(e != NULL)
  {
    error_print(e, errors->output_stream);
    e = e->next;
  }
}

static errormsg_t* make_errorv(source_t* source, size_t line, size_t pos,
  const char* fmt, va_list ap)
{
  char buf[LINE_LEN];
  vsnprintf(buf, LINE_LEN, fmt, ap);

  errormsg_t* e = error_alloc();

  if(source != NULL)
    e->file = error_strdup(source->file);

  e->line = line;
  e->pos = pos;
  e->msg = error_strdup(buf);

  if((source != NULL) && (line != 0))
  {
    size_t tline = 1;
    size_t tpos = 0;

    while((tline < e->line) && (tpos < source->len))
    {
      if(source->m[tpos] == '\n')
        tline++;

      tpos++;
    }

    size_t start = tpos;

    while((tpos < source->len) && (source->m[tpos] != '\n'))
      tpos++;

    size_t len = tpos - start;

    if(len >= sizeof(buf))
      len = sizeof(buf) - 1;

    memcpy(buf, &source->m[start], len);
    buf[len] = '\0';
    e->source = error_strdup(buf);
  }

  return e;
}

void errorv(errors_t* errors, source_t* source, size_t line, size_t pos,
  const char* fmt, va_list ap)
{
  errorv_in_copy(errors, COPY_NONE, source, line, pos, fmt, ap);
}

void errorv_in_copy(errors_t* errors, copy_kind_t copy_kind, source_t* source,
  size_t line, size_t pos, const char* fmt, va_list ap)
{
  errormsg_t* e = make_errorv(source, line, pos, fmt, ap);
  e->copy_kind = (uint8_t)copy_kind;
  errors_push(errors, e);
}

void errorv_continue(errors_t* errors, source_t* source, size_t line,
  size_t pos, const char* fmt, va_list ap)
{
  errorv_continue_in_copy(errors, COPY_NONE, source, line, pos, fmt, ap);
}

void errorv_continue_in_copy(errors_t* errors, copy_kind_t copy_kind,
  source_t* source, size_t line, size_t pos, const char* fmt, va_list ap)
{
  errormsg_t* e = make_errorv(source, line, pos, fmt, ap);
  e->copy_kind = (uint8_t)copy_kind;
  errors_continue(errors, e);
}

void error(errors_t* errors, source_t* source, size_t line, size_t pos,
  const char* fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  errorv(errors, source, line, pos, fmt, ap);
  va_end(ap);
}

void error_continue(errors_t* errors, source_t* source, size_t line, size_t pos,
  const char* fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  errorv_continue(errors, source, line, pos, fmt, ap);
  va_end(ap);
}

void errorframev(errorframe_t* frame, source_t* source, size_t line,
  size_t pos, const char* fmt, va_list ap)
{
  errorframev_in_copy(frame, COPY_NONE, source, line, pos, fmt, ap);
}

void errorframev_in_copy(errorframe_t* frame, copy_kind_t copy_kind,
  source_t* source, size_t line, size_t pos, const char* fmt, va_list ap)
{
  pony_assert(frame != NULL);
  errormsg_t* e = make_errorv(source, line, pos, fmt, ap);
  e->copy_kind = (uint8_t)copy_kind;
  append_to_frame(frame, e);
}

void errorframe(errorframe_t* frame, source_t* source, size_t line, size_t pos,
  const char* fmt, ...)
{
  pony_assert(frame != NULL);

  va_list ap;
  va_start(ap, fmt);
  errorframev(frame, source, line, pos, fmt, ap);
  va_end(ap);
}

static errormsg_t* make_errorfv(const char* file, const char* fmt, va_list ap)
{
  char buf[LINE_LEN];
  vsnprintf(buf, LINE_LEN, fmt, ap);

  errormsg_t* e = error_alloc();

  e->file = error_strdup(file);
  e->msg = error_strdup(buf);
  return e;
}

static errormsg_t* make_errorfv_at(const char* file, size_t line, size_t pos,
  const char* fmt, va_list ap)
{
  errormsg_t* e = make_errorfv(file, fmt, ap);
  e->line = line;
  e->pos = pos;
  return e;
}


void errorf_at(errors_t* errors, const char* file, size_t line, size_t pos,
  const char* fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  errors_push(errors, make_errorfv_at(file, line, pos, fmt, ap));
  va_end(ap);
}


void errorf_at_continue(errors_t* errors, const char* file, size_t line,
  size_t pos, const char* fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  errors_continue(errors, make_errorfv_at(file, line, pos, fmt, ap));
  va_end(ap);
}


void errorfv(errors_t* errors, const char* file, const char* fmt, va_list ap)
{
  errors_push(errors, make_errorfv(file, fmt, ap));
}

void errorfv_continue(errors_t* errors, const char* file, const char* fmt,
  va_list ap)
{
  errors_continue(errors, make_errorfv(file, fmt, ap));
}

void errorf(errors_t* errors, const char* file, const char* fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  errorfv(errors, file, fmt, ap);
  va_end(ap);
}

void errorf_continue(errors_t* errors, const char* file, const char* fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  errorfv_continue(errors, file, fmt, ap);
  va_end(ap);
}

void errorframe_append(errorframe_t* first, errorframe_t* second)
{
  pony_assert(first != NULL);
  pony_assert(second != NULL);

  append_to_frame(first, *second);
  *second = NULL;
}

void errorframe_report(errorframe_t* frame, errors_t* errors)
{
  pony_assert(frame != NULL);

  if(*frame != NULL)
    errors_push(errors, *frame);

  *frame = NULL;
}

void errorframe_report_distinct(errorframe_t* frame, errors_t* errors)
{
  pony_assert(frame != NULL);

  if((*frame != NULL) && ((*frame)->copy_kind == COPY_SAME))
    (*frame)->copy_kind = COPY_RETYPED;

  errorframe_report(frame, errors);
}

void errorframe_discard(errorframe_t* frame)
{
  pony_assert(frame != NULL);

  error_free(*frame);
  *frame = NULL;
}

bool errorframe_discard_if(bool accepted, errorframe_t* frame)
{
  if(accepted)
    errorframe_discard(frame);

  return accepted;
}

bool errorframe_contains(errorframe_t* frame, const char* msg)
{
  pony_assert(frame != NULL);

  for(errormsg_t* e = *frame; e != NULL; e = e->frame)
  {
    if((e->msg != NULL) && (strcmp(e->msg, msg) == 0))
      return true;
  }

  return false;
}

void errorframe_remove(errorframe_t* frame, const char* msg)
{
  pony_assert(frame != NULL);
  errormsg_t** link = frame;

  while(*link != NULL)
  {
    errormsg_t* e = *link;

    if((e->msg != NULL) && (strcmp(e->msg, msg) == 0))
    {
      *link = e->frame;
      e->frame = NULL;
      error_free(e);
    }
    else
    {
      link = &e->frame;
    }
  }
}


static bool is_provided_note(errormsg_t* e)
{
  return (e->msg != NULL) &&
    (strncmp(e->msg, PROVIDED_NOTE_START,
      strlen(PROVIDED_NOTE_START)) == 0) &&
    (strstr(e->msg, PROVIDED_NOTE_INHERITED) != NULL);
}

void errors_add_provided_note(errors_t* errors, source_t* source, size_t line,
  size_t pos, const char* fmt, ...)
{
  for(errormsg_t* e = first_held(errors); e != NULL; e = e->next)
  {
    // An error gets one note, after its other notes.
    errormsg_t* prev = e;
    errormsg_t* f = e->frame;
    bool noted = false;

    while(f != NULL)
    {
      if(is_provided_note(f))
        noted = true;

      prev = f;
      f = f->frame;
    }

    if(noted)
      continue;

    va_list ap;
    va_start(ap, fmt);
    errormsg_t* note = make_errorv(source, line, pos, fmt, ap);
    va_end(ap);

    note->frame = prev->frame;
    prev->frame = note;
  }
}
