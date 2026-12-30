#define PONY_WANT_ATOMIC_DEFS

#include "start.h"
#include "pony_version.h"
#include "scheduler.h"
#include "cpu.h"
#include "../mem/heap.h"
#include "../mem/pool.h"
#include "../actor/actor.h"
#include "../gc/cycle.h"
#include "../gc/sections.h"
#include "../lang/process.h"
#include "../lang/socket.h"
#include "../lang/stdfd.h"
#include "../options/options.h"
#include "../tracing/tracing.h"
#include "ponyassert.h"
#include "create_file.h"
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

static bool write_i32_le(FILE* f, int32_t val)
{
  uint8_t buf[4];
  uint32_t u = (uint32_t)val;
  buf[0] = (uint8_t)(u);
  buf[1] = (uint8_t)(u >> 8);
  buf[2] = (uint8_t)(u >> 16);
  buf[3] = (uint8_t)(u >> 24);
  return fwrite(buf, 1, 4, f) == 4;
}

static bool write_i64_le(FILE* f, int64_t val)
{
  uint8_t buf[8];
  uint64_t u = (uint64_t)val;
  buf[0] = (uint8_t)(u);
  buf[1] = (uint8_t)(u >> 8);
  buf[2] = (uint8_t)(u >> 16);
  buf[3] = (uint8_t)(u >> 24);
  buf[4] = (uint8_t)(u >> 32);
  buf[5] = (uint8_t)(u >> 40);
  buf[6] = (uint8_t)(u >> 48);
  buf[7] = (uint8_t)(u >> 56);
  return fwrite(buf, 1, 8, f) == 8;
}

PONY_EXTERN_C_BEGIN
PONY_API int32_t pony_mutant_selector = 0;
PONY_API int32_t pony_mutate_enabled = 0;
PONY_API int64_t* pony_coverage_counters = NULL;
PONY_API int32_t pony_coverage_count = 0;

PONY_API void pony_coverage_init(int32_t count)
{
  if(count <= 0)
    return;

  pony_coverage_counters = (int64_t*)calloc(count, sizeof(int64_t));

  if(pony_coverage_counters == NULL)
  {
    fprintf(stderr, "error: failed to allocate coverage counters\n");
    abort();
  }

  pony_coverage_count = count;
}

PONY_API void pony_coverage_write(const char* binary_path)
{
  if(pony_coverage_counters == NULL || pony_coverage_count <= 0)
    return;

  // Mutant runs would overwrite the file with single-mutant data,
  // corrupting the baseline coverage used for filtering.
  if(pony_mutant_selector != 0)
  {
    free(pony_coverage_counters);
    pony_coverage_counters = NULL;
    return;
  }

  size_t path_len = strlen(binary_path) + 10;
  char* path = (char*)malloc(path_len);

  if(path == NULL)
  {
    free(pony_coverage_counters);
    pony_coverage_counters = NULL;
    return;
  }

  snprintf(path, path_len, "%s.coverage", binary_path);

  // Only the user who runs the program may write it: pony-mutate rejects a
  // coverage file that others can write.
  FILE* f = ponyint_create_file(path, 0644, PONY_CREATE_BINARY);

  if(f == NULL)
  {
    fprintf(stderr, "warning: cannot write coverage file %s: %s\n", path,
      strerror(errno));
  }
  else
  {
    bool ok = write_i32_le(f, pony_coverage_count);

    for(int32_t i = 0; ok && (i < pony_coverage_count); i++)
      ok = write_i64_le(f, pony_coverage_counters[i]);

    fclose(f);

    if(!ok)
    {
      fprintf(stderr, "warning: coverage file %s may be incomplete\n", path);
      remove(path);
    }
  }

  free(path);
  free(pony_coverage_counters);
  pony_coverage_counters = NULL;
}
PONY_EXTERN_C_END

typedef enum running_kind_t
{
  NOT_RUNNING,
  RUNNING
} running_kind_t;

// global data
static PONY_ATOMIC(bool) initialised;
static PONY_ATOMIC(running_kind_t) running;
static PONY_ATOMIC(int) rt_exit_code;

static pony_language_features_init_t language_init;

enum
{
  OPT_MAXTHREADS,
  OPT_MINTHREADS,
  OPT_NOSCALE,
  OPT_SUSPENDTHRESHOLD,
  OPT_CDINTERVAL,
  OPT_GCINITIAL,
  OPT_GCFACTOR,
  OPT_NOYIELD,
  OPT_NOBLOCK,
  OPT_PIN,
  OPT_PINASIO,
  OPT_PINPAT,
  OPT_STATSINTERVAL,
  OPT_MEMORYPROFILE,
  OPT_VERSION,
#if defined(USE_SYSTEMATIC_TESTING)
  OPT_SYSTEMATIC_TESTING_SEED,
#endif
  OPT_TRACING_FORMAT,
  OPT_TRACING_OUTPUT,
  OPT_TRACING_ENABLED_CATEGORIES_PATTERNS,
  OPT_TRACING_MODE,
  OPT_TRACING_FLIGHT_RECORDER_EVENTS_SIZE,
  OPT_TRACING_FLIGHT_RECORDER_HANDLE_TERM_INT,
  OPT_PINTRACING,
  OPT_PONYHELP
};

static opt_arg_t args[] =
{
  {"ponymaxthreads", 0, OPT_ARG_REQUIRED, OPT_MAXTHREADS},
  {"ponyminthreads", 0, OPT_ARG_REQUIRED, OPT_MINTHREADS},
  {"ponynoscale", 0, OPT_ARG_NONE, OPT_NOSCALE},
  {"ponysuspendthreshold", 0, OPT_ARG_REQUIRED, OPT_SUSPENDTHRESHOLD},
  {"ponycdinterval", 0, OPT_ARG_REQUIRED, OPT_CDINTERVAL},
  {"ponygcinitial", 0, OPT_ARG_REQUIRED, OPT_GCINITIAL},
  {"ponygcfactor", 0, OPT_ARG_REQUIRED, OPT_GCFACTOR},
  {"ponynoyield", 0, OPT_ARG_NONE, OPT_NOYIELD},
  {"ponynoblock", 0, OPT_ARG_NONE, OPT_NOBLOCK},
  {"ponypin", 0, OPT_ARG_NONE, OPT_PIN},
  {"ponypinasio", 0, OPT_ARG_NONE, OPT_PINASIO},
  {"ponypinpinnedactorthread", 0, OPT_ARG_NONE, OPT_PINPAT},
  {"ponyprintstatsinterval", 0, OPT_ARG_REQUIRED, OPT_STATSINTERVAL},
  {"ponymemoryprofile", 0, OPT_ARG_REQUIRED, OPT_MEMORYPROFILE},
  {"ponyversion", 0, OPT_ARG_NONE, OPT_VERSION},
#if defined(USE_SYSTEMATIC_TESTING)
  {"ponysystematictestingseed", 0, OPT_ARG_REQUIRED, OPT_SYSTEMATIC_TESTING_SEED},
#endif
  {"ponyhelp", 0, OPT_ARG_NONE, OPT_PONYHELP},
  {"ponytracingformat", 0, OPT_ARG_REQUIRED, OPT_TRACING_FORMAT},
  {"ponytracingoutput", 0, OPT_ARG_REQUIRED, OPT_TRACING_OUTPUT},
  {"ponytracingcategories", 0, OPT_ARG_REQUIRED, OPT_TRACING_ENABLED_CATEGORIES_PATTERNS},
  {"ponytracingmode", 0, OPT_ARG_REQUIRED, OPT_TRACING_MODE},
  {"ponytracingflightrecorderbuffer", 0, OPT_ARG_REQUIRED, OPT_TRACING_FLIGHT_RECORDER_EVENTS_SIZE},
  {"ponytracingflightrecorderhandletermint", 0, OPT_ARG_NONE, OPT_TRACING_FLIGHT_RECORDER_HANDLE_TERM_INT},
  {"ponypintracingthread", 0, OPT_ARG_NONE, OPT_PINTRACING},

  OPT_ARGS_FINISH
};

#ifdef __cplusplus
extern "C" {
#endif
// ponyc gives this name to Main's runtime_override_defaults method.
// GENNAME_RUNTIME_OVERRIDE_DEFAULTS in src/libponyc/codegen/genname.h has to be
// the same, or programs don't link.
void Main_runtime_override_defaults_oo(options_t* opt);
#ifdef __cplusplus
}
#endif

static const char* arg_name(const int id) {
  for(const opt_arg_t* arg = args; arg->long_opt != NULL; arg++)
  {
    if(arg->id == (uint32_t)id)
      return arg->long_opt;
  }

  return "";
}

// The exit code for a rejected runtime option. A negative code is not the same
// value on every platform: a POSIX exit status carries only the low 8 bits, so
// -1 arrives there as 255, while a Windows exit code carries all 32 bits and -1
// arrives as 4294967295.
#define BAD_OPTION_EXIT_CODE 255

// Spells a bound macro's literal text in a message.
#define OPT_STRINGIFY_(x) #x
#define OPT_STRINGIFY(x) OPT_STRINGIFY_(x)

// gc_initial is the exponent N of a 2^N byte GC threshold.
// ponyint_heap_setinitialgc computes `(size_t)1 << N`, which is undefined once
// N reaches the bit width of size_t.
#define GC_INITIAL_LIMIT (sizeof(size_t) * 8)

typedef enum parse_whole_result_t
{
  PARSE_WHOLE_OK,
  PARSE_WHOLE_BELOW_MIN,
  PARSE_WHOLE_ERR
} parse_whole_result_t;

static void clear_err(char* err_buf, size_t err_cap)
{
  if((err_buf != NULL) && (err_cap > 0))
    err_buf[0] = '\0';
}

static void format_err(char* err_buf, size_t err_cap, const char* fmt, ...)
{
  if((err_buf == NULL) || (err_cap == 0))
    return;

  va_list ap;
  va_start(ap, fmt);
  vsnprintf(err_buf, err_cap, fmt, ap);
  va_end(ap);
}

static void format_opt_err(char* err_buf, size_t err_cap, int id,
  const char* msg)
{
  format_err(err_buf, err_cap, "--%s %s", arg_name(id), msg);
}

// Parse a whole decimal number, allowing whitespace around it. Writes an error
// for the option and returns PARSE_WHOLE_ERR when the value isn't a whole
// number or is larger than max. Returns PARSE_WHOLE_BELOW_MIN when the value
// is below min, so the caller can report its own minimum; otherwise stores the
// value and returns PARSE_WHOLE_OK.
static parse_whole_result_t parse_whole(int id, uint64_t* target, uint64_t min,
  uint64_t max, const char* value, char* err_buf, size_t err_cap)
{
  const char* p = value;
  while(isspace((unsigned char)*p))
    p++;

  // strtoull would wrap a negative value, so read the sign here.
  bool negative = (*p == '-');
  if(negative || (*p == '+'))
    p++;

  if(!isdigit((unsigned char)*p))
  {
    format_opt_err(err_buf, err_cap, id, "must be a whole number");
    return PARSE_WHOLE_ERR;
  }

  char* end;
  errno = 0;
  unsigned long long v = strtoull(p, &end, 10);
  const char* rest = end;
  while(isspace((unsigned char)*rest))
    rest++;

  if(*rest != '\0')
  {
    format_opt_err(err_buf, err_cap, id, "must be a whole number");
    return PARSE_WHOLE_ERR;
  }

  // A negative number is below any min, except that -0 is 0.
  if(negative && (v != 0))
    return PARSE_WHOLE_BELOW_MIN;

  if((errno == ERANGE) || (v > max))
  {
    format_opt_err(err_buf, err_cap, id, "is too large");
    return PARSE_WHOLE_ERR;
  }

  if(v < min)
    return PARSE_WHOLE_BELOW_MIN;

  *target = (uint64_t)v;
  return PARSE_WHOLE_OK;
}

static parse_whole_result_t parse_uint(int id, uint32_t* target, uint32_t min,
  const char* value, char* err_buf, size_t err_cap)
{
  uint64_t v;
  parse_whole_result_t r = parse_whole(id, &v, min, UINT32_MAX, value,
    err_buf, err_cap);
  if(r != PARSE_WHOLE_OK)
    return r;
  *target = (uint32_t)v;
  return PARSE_WHOLE_OK;
}

#if defined(USE_SYSTEMATIC_TESTING)
static parse_whole_result_t parse_uint64(int id, uint64_t* target, uint64_t min,
  const char* value, char* err_buf, size_t err_cap)
{
  return parse_whole(id, target, min, UINT64_MAX, value, err_buf, err_cap);
}
#endif

static parse_whole_result_t parse_size(int id, size_t* target, size_t min,
  size_t max, const char* value, char* err_buf, size_t err_cap)
{
  uint64_t v;
  parse_whole_result_t r = parse_whole(id, &v, min, max, value,
    err_buf, err_cap);
  if(r != PARSE_WHOLE_OK)
    return r;
  *target = (size_t)v;
  return PARSE_WHOLE_OK;
}

static int parse_udouble(double* target, double min, const char* value)
{
  char* end;
  double v = strtod(value, &end);
  // strtod skips leading whitespace; allow trailing whitespace too.
  const char* rest = end;
  while(isspace((unsigned char)*rest))
    rest++;
  if((end == value) || (*rest != '\0') || !isfinite(v) ||
    (v < (min < 0 ? 0 : min)))
  {
    return 1;
  }
  *target = v;
  return 0;
}

void ponyint_options_init(options_t* opt)
{
  memset(opt, 0, sizeof(options_t));

  opt->cd_detect_interval = 100;
  opt->gc_initial = 14;
  opt->gc_factor = 2.0;
  opt->stats_interval = UINT32_MAX;
  opt->tracing_format = (char*)"json";
  opt->tracing_output = (char*)"ponytrace.json";
  opt->tracing_enabled_categories_patterns = (char*)"";
  opt->tracing_mode = (char*)"file";
  opt->tracing_flight_recorder_events_size = 16384;
}

bool ponyint_options_parse(int* argc, char** argv, options_t* opt,
  bool* override_noscale_conflict, char* err_buf, size_t err_cap)
{
  clear_err(err_buf, err_cap);

  // An override ponyminthreads of 0 is the same as not setting it, so only a
  // nonzero one conflicts with ponynoscale.
  if(override_noscale_conflict != NULL)
    *override_noscale_conflict = opt->noscale && (opt->min_threads != 0);

  opt_state_t s;
  int id;
  ponyint_opt_init(args, &s, argc, argv);
  bool minthreads_set = false;

  while((id = ponyint_opt_next(&s)) != -1)
  {
    parse_whole_result_t r;

    switch(id)
    {
      case OPT_MAXTHREADS:
        r = parse_uint(id, &opt->threads, 1, s.arg_val, err_buf, err_cap);
        if(r == PARSE_WHOLE_BELOW_MIN)
          format_opt_err(err_buf, err_cap, id, "can't be less than 1");
        if(r != PARSE_WHOLE_OK)
          return false;
        break;
      case OPT_MINTHREADS:
        r = parse_uint(id, &opt->min_threads, 0, s.arg_val, err_buf, err_cap);
        if(r == PARSE_WHOLE_BELOW_MIN)
          format_opt_err(err_buf, err_cap, id, "can't be less than 0");
        if(r != PARSE_WHOLE_OK)
          return false;
        minthreads_set = true;
        break;
      case OPT_NOSCALE:
        opt->noscale = true;
        break;
      case OPT_SUSPENDTHRESHOLD:
        r = parse_uint(id, &opt->thread_suspend_threshold,
          SUSPEND_THRESHOLD_MIN, s.arg_val, err_buf, err_cap);
        if(r == PARSE_WHOLE_BELOW_MIN)
        {
          format_opt_err(err_buf, err_cap, id,
            "can't be less than " OPT_STRINGIFY(SUSPEND_THRESHOLD_MIN));
        }
        if(r != PARSE_WHOLE_OK)
          return false;
        if(opt->thread_suspend_threshold > SUSPEND_THRESHOLD_MAX)
        {
          format_opt_err(err_buf, err_cap, id,
            "can't be more than " OPT_STRINGIFY(SUSPEND_THRESHOLD_MAX));
          return false;
        }
        break;
      case OPT_CDINTERVAL:
        r = parse_uint(id, &opt->cd_detect_interval, CD_INTERVAL_MIN, s.arg_val,
          err_buf, err_cap);
        if(r == PARSE_WHOLE_BELOW_MIN)
        {
          format_opt_err(err_buf, err_cap, id,
            "can't be less than " OPT_STRINGIFY(CD_INTERVAL_MIN));
        }
        if(r != PARSE_WHOLE_OK)
          return false;
        if(opt->cd_detect_interval > CD_INTERVAL_MAX)
        {
          format_opt_err(err_buf, err_cap, id,
            "can't be more than " OPT_STRINGIFY(CD_INTERVAL_MAX));
          return false;
        }
        break;
      case OPT_GCINITIAL:
        r = parse_size(id, &opt->gc_initial, 0, SIZE_MAX, s.arg_val,
          err_buf, err_cap);
        if(r == PARSE_WHOLE_BELOW_MIN)
          format_opt_err(err_buf, err_cap, id, "can't be less than 0");
        if(r != PARSE_WHOLE_OK)
          return false;
        if(opt->gc_initial >= GC_INITIAL_LIMIT)
        {
          format_err(err_buf, err_cap, "--%s can't be %d or greater",
            arg_name(id), (int)GC_INITIAL_LIMIT);
          return false;
        }
        break;
      case OPT_GCFACTOR:
        if(parse_udouble(&opt->gc_factor, 1.0, s.arg_val))
        {
          format_opt_err(err_buf, err_cap, id,
            "must be a finite number of at least 1.0");
          return false;
        }
        break;
      case OPT_NOYIELD: opt->noyield = true; break;
      case OPT_NOBLOCK: opt->noblock = true; break;
      case OPT_PIN: opt->pin = true; break;
      case OPT_PINASIO: opt->pinasio = true; break;
      case OPT_PINPAT: opt->pinpat = true; break;
      case OPT_STATSINTERVAL:
        r = parse_uint(id, &opt->stats_interval, 1, s.arg_val,
          err_buf, err_cap);
        if(r == PARSE_WHOLE_BELOW_MIN)
          format_opt_err(err_buf, err_cap, id, "can't be less than 1 second");
        if(r != PARSE_WHOLE_OK)
          return false;
        break;
      case OPT_MEMORYPROFILE:
        r = parse_uint(id, &opt->memory_profile, 1, s.arg_val,
          err_buf, err_cap);
        if(r == PARSE_WHOLE_BELOW_MIN)
          format_opt_err(err_buf, err_cap, id, "must be between 1 and 10");
        if(r != PARSE_WHOLE_OK)
          return false;
        if(opt->memory_profile > 10)
        {
          format_opt_err(err_buf, err_cap, id, "must be between 1 and 10");
          return false;
        }
        break;
      case OPT_VERSION: opt->version = true; break;
#if defined(USE_SYSTEMATIC_TESTING)
      case OPT_SYSTEMATIC_TESTING_SEED:
        r = parse_uint64(id, &opt->systematic_testing_seed, 1, s.arg_val,
          err_buf, err_cap);
        if(r == PARSE_WHOLE_BELOW_MIN)
          format_opt_err(err_buf, err_cap, id, "can't be less than 1");
        if(r != PARSE_WHOLE_OK)
          return false;
        break;
#endif
      case OPT_PONYHELP: opt->ponyhelp = true; break;
      case OPT_TRACING_FORMAT: opt->tracing_format = s.arg_val; break;
      case OPT_TRACING_OUTPUT: opt->tracing_output = s.arg_val; break;
      case OPT_TRACING_ENABLED_CATEGORIES_PATTERNS:
        opt->tracing_enabled_categories_patterns = s.arg_val;
        break;
      case OPT_TRACING_MODE: opt->tracing_mode = s.arg_val; break;
      case OPT_TRACING_FLIGHT_RECORDER_EVENTS_SIZE:
        r = parse_size(id, &opt->tracing_flight_recorder_events_size, 1,
          ponyint_tracing_max_flight_recorder_events(), s.arg_val,
          err_buf, err_cap);
        if(r == PARSE_WHOLE_BELOW_MIN)
          format_opt_err(err_buf, err_cap, id, "can't be less than 1");
        if(r != PARSE_WHOLE_OK)
          return false;
        break;
      case OPT_TRACING_FLIGHT_RECORDER_HANDLE_TERM_INT:
        opt->tracing_flight_recorder_handle_term_int = true;
        break;
      case OPT_PINTRACING: opt->pintracing = true; break;

      case -2:
        // an error message has been printed by ponyint_opt_next
        return false;

      default:
        return false;
    }
  }

  if(opt->noscale && minthreads_set)
  {
    format_err(err_buf, err_cap, "--%s & --%s are mutually exclusive",
      arg_name(OPT_MINTHREADS), arg_name(OPT_NOSCALE));
    return false;
  }

  argv[*argc] = NULL;
  return true;
}

bool ponyint_options_validate(const options_t* opt,
  bool override_noscale_conflict, char* err_buf, size_t err_cap)
{
  clear_err(err_buf, err_cap);

  // Error messages omit "--" because ponyint_options_parse already checks CLI
  // flags; failures here come from RuntimeOptions.
  if(override_noscale_conflict)
  {
    format_err(err_buf, err_cap,
      "ponyminthreads & ponynoscale are mutually exclusive");
    return false;
  }

  if(opt->gc_initial >= GC_INITIAL_LIMIT)
  {
    format_err(err_buf, err_cap, "ponygcinitial is too large");
    return false;
  }

  if(opt->tracing_flight_recorder_events_size == 0)
  {
    format_err(err_buf, err_cap,
      "ponytracingflightrecorderbuffer can't be less than 1");
    return false;
  }

  if(opt->tracing_flight_recorder_events_size >
    ponyint_tracing_max_flight_recorder_events())
  {
    format_err(err_buf, err_cap,
      "ponytracingflightrecorderbuffer is too large");
    return false;
  }

  // 0 is the unset default (1 ms in the scheduler), so only the maximum
  // applies here.
  if(opt->thread_suspend_threshold > SUSPEND_THRESHOLD_MAX)
  {
    format_err(err_buf, err_cap,
      "ponysuspendthreshold can't be more than "
      OPT_STRINGIFY(SUSPEND_THRESHOLD_MAX));
    return false;
  }

  if(opt->cd_detect_interval < CD_INTERVAL_MIN)
  {
    format_err(err_buf, err_cap,
      "ponycdinterval can't be less than " OPT_STRINGIFY(CD_INTERVAL_MIN));
    return false;
  }

  if(opt->cd_detect_interval > CD_INTERVAL_MAX)
  {
    format_err(err_buf, err_cap,
      "ponycdinterval can't be more than " OPT_STRINGIFY(CD_INTERVAL_MAX));
    return false;
  }

  if(!isfinite(opt->gc_factor) || (opt->gc_factor < 1.0))
  {
    format_err(err_buf, err_cap,
      "ponygcfactor must be a finite number of at least 1.0");
    return false;
  }

  if(opt->stats_interval == 0)
  {
    format_err(err_buf, err_cap,
      "ponyprintstatsinterval can't be less than 1 second");
    return false;
  }

  if(opt->memory_profile > 10)
  {
    format_err(err_buf, err_cap,
      "ponymemoryprofile must be between 1 and 10");
    return false;
  }

  return true;
}

bool ponyint_options_resolve_threads(options_t* opt, uint32_t cpu_count,
  char* err_buf, size_t err_cap)
{
  clear_err(err_buf, err_cap);

  if(opt->threads == 0)
  {
    opt->threads = cpu_count;
  }
  else if(opt->threads > cpu_count)
  {
    format_err(err_buf, err_cap,
      "Can't have --%s > physical cores, the number of threads you'd be "
      "running with (%u > %u)",
      arg_name(OPT_MAXTHREADS), opt->threads, cpu_count);
    return false;
  }

  // The thread count is final only here, after the core-count default.
  if(opt->noscale)
    opt->min_threads = opt->threads;

  if(opt->min_threads > opt->threads)
  {
    format_err(err_buf, err_cap, "Can't have --%s > --%s (%u > %u)",
      arg_name(OPT_MINTHREADS), arg_name(OPT_MAXTHREADS),
      opt->min_threads, opt->threads);
    return false;
  }

  return true;
}

#if defined(PLATFORM_IS_MACOSX)
// The system's fork handlers lock the process's random number generator before
// a fork and unlock it after, but the first request for random bytes resets
// that lock. If one thread forks while another makes the process's first
// request for random bytes, the parent's handler unlocks a lock it doesn't hold
// and the system aborts the process. A request here, before the runtime starts
// any thread, sets the generator up before any runtime thread can fork.
static void init_random_generator()
{
  uint8_t bytes[1];
  arc4random_buf(bytes, sizeof(bytes));
}
#endif

PONY_API int pony_init(int argc, char** argv)
{
  bool prev_init = atomic_exchange_explicit(&initialised, true,
    memory_order_relaxed);
  (void)prev_init;
  pony_assert(!prev_init);
  pony_assert(
    atomic_load_explicit(&running, memory_order_relaxed) == NOT_RUNNING);

#if defined(PLATFORM_IS_MACOSX)
  init_random_generator();
#endif

  options_t opt;
  ponyint_options_init(&opt);

  ponyint_section_bounds_init();
  ponyint_register_thread();

  // Allow override via bare function on Main actor
  Main_runtime_override_defaults_oo(&opt);

  bool override_noscale_conflict = false;
  char err_buf[256];
  if(!ponyint_options_parse(&argc, argv, &opt, &override_noscale_conflict,
    err_buf, sizeof(err_buf)))
  {
    if(err_buf[0] != '\0')
      printf("%s\n", err_buf);
    exit(BAD_OPTION_EXIT_CODE);
  }

  if(pony_mutate_enabled)
  {
    const char* mutant_env = getenv("PONY_MUTANT_ID");
    if(mutant_env != NULL)
    {
      char* end;
      long val = strtol(mutant_env, &end, 10);

      if(*end != '\0' || end == mutant_env)
      {
        fprintf(stderr,
          "warning: PONY_MUTANT_ID '%s' is not a valid integer, ignoring\n",
          mutant_env);
      }
      else if(val < INT32_MIN || val > INT32_MAX)
      {
        fprintf(stderr,
          "warning: PONY_MUTANT_ID '%s' is out of range, ignoring\n",
          mutant_env);
      }
      else
      {
        pony_mutant_selector = (int32_t)val;
      }
    }
  }

  if (opt.ponyhelp) {
    printf("%s", PONYRT_HELP);
    exit(0);
  }

  if (opt.version) {
#ifdef _MSC_VER
        printf("%s %d\n", PONY_VERSION_STR, _MSC_VER);
#else
        printf("%s\n", PONY_VERSION_STR);
#endif
    exit(0);
  }

  if(!ponyint_options_validate(&opt, override_noscale_conflict, err_buf,
    sizeof(err_buf)))
  {
    printf("%s\n", err_buf);
    exit(BAD_OPTION_EXIT_CODE);
  }

  // 0 leaves the allocator's rung-3 default in place.
  if(opt.memory_profile != 0)
    ponyint_pool_set_memory_profile(opt.memory_profile);

  ponyint_cpu_init();

  if(!ponyint_options_resolve_threads(&opt, ponyint_cpu_count(), err_buf,
    sizeof(err_buf)))
  {
    printf("%s\n", err_buf);
    exit(BAD_OPTION_EXIT_CODE);
  }

  // The runtime can also start a thread for asynchronous I/O and one for
  // tracing.
  ponyint_thread_fit_stack_size(opt.threads + 2);

#ifndef USE_RUNTIMESTATS
  if(opt.stats_interval != UINT32_MAX)
    printf("Printing runtime stats requires building with RUNTIMESTATS enabled. Ignoring.\n");
#endif

  ponyint_heap_setinitialgc(opt.gc_initial);
  ponyint_heap_setnextgcfactor(opt.gc_factor);
  ponyint_actor_setnoblock(opt.noblock);

  pony_exitcode(0);

  TRACING_INIT(opt.tracing_format, opt.tracing_output, opt.tracing_enabled_categories_patterns, opt.tracing_mode, opt.tracing_flight_recorder_events_size, opt.tracing_flight_recorder_handle_term_int);
#define PIN_TRACING_CPU opt.pintracing

  pony_ctx_t* ctx = ponyint_sched_init(opt.threads, opt.noyield, opt.pin,
    opt.pinasio, opt.pinpat, opt.min_threads, opt.thread_suspend_threshold,
    opt.stats_interval, PIN_TRACING_CPU
#if defined(USE_SYSTEMATIC_TESTING)
    , opt.systematic_testing_seed);
#else
    );
#endif

  ponyint_cycle_create(ctx, opt.cd_detect_interval);

  TRACING_RUNTIME_INIT(opt.threads, opt.min_threads);

  return argc;
}

// Changing this signature means updating the prototype the compiler declares
// (codegen.c) and the call it emits (genexe.cc). Nothing checks the three
// against each other -- the linker resolves C symbols by name without checking
// arity or types -- so a mismatch miscompiles silently.
PONY_API bool pony_start(int* exit_code,
  const pony_language_features_init_t* language_features)
{
  pony_assert(atomic_load_explicit(&initialised, memory_order_relaxed));

  // Guard against starting the runtime more than once. This latches to RUNNING
  // and is never cleared: the runtime runs once per process, so neither a
  // failed start below nor a completed run rolls it back.
  running_kind_t prev_running = atomic_exchange_explicit(&running,
    RUNNING, memory_order_relaxed);
  (void)prev_running;
  pony_assert(prev_running == NOT_RUNNING);

  if(language_features != NULL)
  {
    memcpy(&language_init, language_features,
      sizeof(pony_language_features_init_t));

    if(language_init.init_network && !ponyint_os_sockets_init())
      return false;
  } else {
    memset(&language_init, 0, sizeof(pony_language_features_init_t));
  }

#ifdef PLATFORM_IS_WINDOWS
  // Work out what stdin is while this is the only thread. The asio thread and
  // the scheduler thread that reads stdin both use it, and it cannot change
  // while the runtime runs.
  ponyint_stdin_init();
#endif

  if(!TRACING_START())
    return false;

  TRACING_RUNTIME_START();

  if(!ponyint_sched_start())
    return false;

  if(language_init.init_network)
    ponyint_os_sockets_final();

  int ec = pony_get_exitcode();

  TRACING_RUNTIME_SHUTDOWN(ec);

  if(exit_code != NULL)
    *exit_code = ec;

  // stop tracing as the last thing the program does
  TRACING_STOP();

  return true;
}

PONY_API void pony_exitcode(int code)
{
  atomic_store_explicit(&rt_exit_code, code, memory_order_release);
}

PONY_API int pony_get_exitcode()
{
  return atomic_load_explicit(&rt_exit_code, memory_order_acquire);
}
