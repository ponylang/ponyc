#define PONY_WANT_ATOMIC_DEFS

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

typedef struct options_t
{
  // concurrent options
  uint32_t threads;
  uint32_t min_threads;
  bool noscale;
  uint32_t thread_suspend_threshold;
  uint32_t cd_detect_interval;
  size_t gc_initial;
  double gc_factor;
  bool noyield;
  bool noblock;
  bool pin;
  bool pinasio;
  bool pinpat;
  uint32_t stats_interval;
  bool version;
  bool ponyhelp;
  uint32_t memory_profile;
  char* tracing_format;
  char* tracing_output;
  char* tracing_enabled_categories_patterns;
  char* tracing_mode;
  size_t tracing_flight_recorder_events_size;
  bool tracing_flight_recorder_handle_term_int;
  bool pintracing;
#if defined(USE_SYSTEMATIC_TESTING)
  uint64_t systematic_testing_seed;
#endif
} options_t;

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

static void err_out(int id, const char* msg) {
  printf("--%s %s\n", arg_name(id), msg);
  exit(BAD_OPTION_EXIT_CODE);
}

// Parse a whole decimal number, allowing whitespace around it. Exits with an
// error for the option when the value isn't a whole number or is larger than
// max. Returns 1 when the value is below min, so the caller can report its own
// minimum; otherwise stores the value and returns 0.
static int parse_whole(int id, uint64_t* target, uint64_t min, uint64_t max,
  const char *value) {
  const char* p = value;
  while (isspace((unsigned char)*p))
    p++;

  // strtoull would wrap a negative value, so read the sign here.
  bool negative = (*p == '-');
  if (negative || (*p == '+'))
    p++;

  if (!isdigit((unsigned char)*p))
    err_out(id, "must be a whole number");

  char* end;
  errno = 0;
  unsigned long long v = strtoull(p, &end, 10);
  const char* rest = end;
  while (isspace((unsigned char)*rest))
    rest++;

  if (*rest != '\0')
    err_out(id, "must be a whole number");

  // A negative number is below any min, except that -0 is 0.
  if (negative && (v != 0))
    return 1;

  if ((errno == ERANGE) || (v > max))
    err_out(id, "is too large");

  if (v < min)
    return 1;

  *target = (uint64_t)v;
  return 0;
}

static int parse_uint(int id, uint32_t* target, uint32_t min,
  const char *value) {
  uint64_t v;
  if (parse_whole(id, &v, min, UINT32_MAX, value))
    return 1;
  *target = (uint32_t)v;
  return 0;
}

#if defined(USE_SYSTEMATIC_TESTING)
static int parse_uint64(int id, uint64_t* target, uint64_t min,
  const char *value) {
  return parse_whole(id, target, min, UINT64_MAX, value);
}
#endif

static int parse_size(int id, size_t* target, size_t min, size_t max,
  const char *value) {
  uint64_t v;
  if (parse_whole(id, &v, min, max, value))
    return 1;
  *target = (size_t)v;
  return 0;
}

static int parse_udouble(double* target, double min, const char *value) {
  char* end;
  double v = strtod(value, &end);
  // strtod skips leading whitespace; allow trailing whitespace too.
  const char* rest = end;
  while (isspace((unsigned char)*rest))
    rest++;
  if ((end == value) || (*rest != '\0') || !isfinite(v) ||
    (v < (min < 0 ? 0 : min))) {
    return 1;
  }
  *target = v;
  return 0;
}

static int parse_opts(int argc, char** argv, options_t* opt)
{
  opt_state_t s;
  int id;
  ponyint_opt_init(args, &s, &argc, argv);
  bool minthreads_set = false;

  while((id = ponyint_opt_next(&s)) != -1)
  {
    switch(id)
    {
      case OPT_MAXTHREADS: if(parse_uint(id, &opt->threads, 1, s.arg_val)) err_out(id, "can't be less than 1"); break;
      case OPT_MINTHREADS: if(parse_uint(id, &opt->min_threads, 0, s.arg_val)) err_out(id, "can't be less than 0"); minthreads_set = true; break;
      case OPT_NOSCALE: opt->noscale = true; break;
      case OPT_SUSPENDTHRESHOLD:
        if(parse_uint(id, &opt->thread_suspend_threshold,
          SUSPEND_THRESHOLD_MIN, s.arg_val))
          err_out(id, "can't be less than " OPT_STRINGIFY(SUSPEND_THRESHOLD_MIN));
        if(opt->thread_suspend_threshold > SUSPEND_THRESHOLD_MAX)
          err_out(id, "can't be more than " OPT_STRINGIFY(SUSPEND_THRESHOLD_MAX));
        break;
      case OPT_CDINTERVAL:
        if(parse_uint(id, &opt->cd_detect_interval, CD_INTERVAL_MIN, s.arg_val))
          err_out(id, "can't be less than " OPT_STRINGIFY(CD_INTERVAL_MIN));
        if(opt->cd_detect_interval > CD_INTERVAL_MAX)
          err_out(id, "can't be more than " OPT_STRINGIFY(CD_INTERVAL_MAX));
        break;
      case OPT_GCINITIAL:
        if(parse_size(id, &opt->gc_initial, 0, SIZE_MAX, s.arg_val))
          err_out(id, "can't be less than 0");
        if(opt->gc_initial >= GC_INITIAL_LIMIT)
        {
          char msg[64];
          snprintf(msg, sizeof(msg), "can't be %d or greater",
            (int)GC_INITIAL_LIMIT);
          err_out(id, msg);
        }
        break;
      case OPT_GCFACTOR: if(parse_udouble(&opt->gc_factor, 1.0, s.arg_val)) err_out(id, "must be a finite number of at least 1.0"); break;
      case OPT_NOYIELD: opt->noyield = true; break;
      case OPT_NOBLOCK: opt->noblock = true; break;
      case OPT_PIN: opt->pin = true; break;
      case OPT_PINASIO: opt->pinasio = true; break;
      case OPT_PINPAT: opt->pinpat = true; break;
      case OPT_STATSINTERVAL: if(parse_uint(id, &opt->stats_interval, 1, s.arg_val)) err_out(id, "can't be less than 1 second"); break;
      case OPT_MEMORYPROFILE:
        if(parse_uint(id, &opt->memory_profile, 1, s.arg_val))
          err_out(id, "must be between 1 and 10");
        if(opt->memory_profile > 10)
          err_out(id, "must be between 1 and 10");
        break;
      case OPT_VERSION: opt->version = true; break;
#if defined(USE_SYSTEMATIC_TESTING)
      case OPT_SYSTEMATIC_TESTING_SEED: if(parse_uint64(id, &opt->systematic_testing_seed, 1, s.arg_val)) err_out(id, "can't be less than 1"); break;
#endif
      case OPT_PONYHELP: opt->ponyhelp = true; break;
      case OPT_TRACING_FORMAT: opt->tracing_format = s.arg_val; break;
      case OPT_TRACING_OUTPUT: opt->tracing_output = s.arg_val; break;
      case OPT_TRACING_ENABLED_CATEGORIES_PATTERNS: opt->tracing_enabled_categories_patterns = s.arg_val; break;
      case OPT_TRACING_MODE: opt->tracing_mode = s.arg_val; break;
      case OPT_TRACING_FLIGHT_RECORDER_EVENTS_SIZE:
        if(parse_size(id, &opt->tracing_flight_recorder_events_size, 1,
          ponyint_tracing_max_flight_recorder_events(), s.arg_val))
          err_out(id, "can't be less than 1");
        break;
      case OPT_TRACING_FLIGHT_RECORDER_HANDLE_TERM_INT: opt->tracing_flight_recorder_handle_term_int = true; break;
      case OPT_PINTRACING: opt->pintracing = true; break;

      case -2:
        // an error message has been printed by ponyint_opt_next
        exit(BAD_OPTION_EXIT_CODE);
        break;

      default:
        exit(BAD_OPTION_EXIT_CODE);
        break;
    }
  }

  if (opt->noscale && minthreads_set)
  {
    printf("--%s & --%s are mutually exclusive\n", arg_name(OPT_MINTHREADS), arg_name(OPT_NOSCALE));
    exit(BAD_OPTION_EXIT_CODE);
  }

  argv[argc] = NULL;
  return argc;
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
  memset(&opt, 0, sizeof(options_t));

  // Defaults.
  opt.min_threads = 0;
  opt.cd_detect_interval = 100;
  opt.gc_initial = 14;
  opt.gc_factor = 2.0f;
  opt.pin = false;
  opt.stats_interval = UINT32_MAX;
#if defined(USE_SYSTEMATIC_TESTING)
  opt.systematic_testing_seed = 0;
#endif
  opt.tracing_format = "json";
  opt.tracing_output = "ponytrace.json";
  opt.tracing_enabled_categories_patterns = "";
  opt.tracing_mode = "file";
  opt.tracing_flight_recorder_events_size = 16384;
  opt.tracing_flight_recorder_handle_term_int = false;
  opt.pintracing = false;

  ponyint_section_bounds_init();
  ponyint_register_thread();

  // Allow override via bare function on Main actor
  Main_runtime_override_defaults_oo(&opt);

  // An override ponyminthreads of 0 is the same as not setting it, so only a
  // nonzero one conflicts with ponynoscale.
  bool override_noscale_conflict = opt.noscale && (opt.min_threads != 0);

  argc = parse_opts(argc, argv, &opt);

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

  // The command line rejected --ponyminthreads with --ponynoscale at parse;
  // this rejects the pair set through RuntimeOptions.
  if(override_noscale_conflict)
  {
    printf("ponyminthreads & ponynoscale are mutually exclusive\n");
    exit(BAD_OPTION_EXIT_CODE);
  }

  // The command line rejected a gc_initial exponent at or above the limit at
  // parse; this rejects one set through RuntimeOptions.
  if(opt.gc_initial >= GC_INITIAL_LIMIT)
  {
    printf("ponygcinitial is too large\n");
    exit(BAD_OPTION_EXIT_CODE);
  }

  // The command line rejected a flight recorder size outside its range at
  // parse; this rejects one set through RuntimeOptions.
  if(opt.tracing_flight_recorder_events_size == 0)
  {
    printf("ponytracingflightrecorderbuffer can't be less than 1\n");
    exit(BAD_OPTION_EXIT_CODE);
  }

  if(opt.tracing_flight_recorder_events_size >
    ponyint_tracing_max_flight_recorder_events())
  {
    printf("ponytracingflightrecorderbuffer is too large\n");
    exit(BAD_OPTION_EXIT_CODE);
  }

  // The command line rejected these out of range at parse; this rejects them
  // set through RuntimeOptions. A suspend threshold of 0 is the default, which
  // the scheduler treats as 1 ms, so only the maximum applies to it here.
  if(opt.thread_suspend_threshold > SUSPEND_THRESHOLD_MAX)
  {
    printf("ponysuspendthreshold can't be more than "
      OPT_STRINGIFY(SUSPEND_THRESHOLD_MAX) "\n");
    exit(BAD_OPTION_EXIT_CODE);
  }

  if(opt.cd_detect_interval < CD_INTERVAL_MIN)
  {
    printf("ponycdinterval can't be less than " OPT_STRINGIFY(CD_INTERVAL_MIN)
      "\n");
    exit(BAD_OPTION_EXIT_CODE);
  }

  if(opt.cd_detect_interval > CD_INTERVAL_MAX)
  {
    printf("ponycdinterval can't be more than " OPT_STRINGIFY(CD_INTERVAL_MAX)
      "\n");
    exit(BAD_OPTION_EXIT_CODE);
  }

  if(!isfinite(opt.gc_factor) || (opt.gc_factor < 1.0))
  {
    printf("ponygcfactor must be a finite number of at least 1.0\n");
    exit(BAD_OPTION_EXIT_CODE);
  }

  if(opt.stats_interval == 0)
  {
    printf("ponyprintstatsinterval can't be less than 1 second\n");
    exit(BAD_OPTION_EXIT_CODE);
  }

  // Apply the memory-profile dial (1-10), after both the override and the
  // command line have set it; the command line wins because parse_opts runs
  // after the override. 0 means neither set it, so the allocator keeps its
  // rung-3 default. The command line rejected an out-of-range value at parse;
  // this rejects one set through RuntimeOptions.
  if(opt.memory_profile != 0)
  {
    if(opt.memory_profile > 10)
    {
      printf("ponymemoryprofile must be between 1 and 10\n");
      exit(BAD_OPTION_EXIT_CODE);
    }
    ponyint_pool_set_memory_profile(opt.memory_profile);
  }

  ponyint_cpu_init();

  if (opt.threads == 0) {
    opt.threads = ponyint_cpu_count();
  }
  else if (opt.threads > ponyint_cpu_count())
  {
    printf("Can't have --%s > physical cores, the number of threads you'd be running with (%u > %u)\n", arg_name(OPT_MAXTHREADS), opt.threads, ponyint_cpu_count());
    exit(BAD_OPTION_EXIT_CODE);
  }

  // The thread count is final only here, after the core-count default.
  if (opt.noscale)
    opt.min_threads = opt.threads;

  if (opt.min_threads > opt.threads)
  {
    printf("Can't have --%s > --%s (%u > %u)\n", arg_name(OPT_MINTHREADS), arg_name(OPT_MAXTHREADS), opt.min_threads, opt.threads);
    exit(BAD_OPTION_EXIT_CODE);
  }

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
