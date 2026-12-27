#ifndef sched_start_h
#define sched_start_h

#include <platform.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

PONY_EXTERN_C_BEGIN

// Field order and types must match `struct RuntimeOptions` in
// `packages/builtin/runtime_options.pony` (passed to
// `Main_runtime_override_defaults_oo`), or runtime overrides corrupt adjacent
// options.
typedef struct options_t
{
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

// Zeroes `opt` and populates the runtime's default option values.
void ponyint_options_init(options_t* opt);

// Parses `--pony*` CLI options from `argc`/`argv` into `opt` and removes them
// from `argv`, setting `argv[*argc] = NULL` on success. Before modifying `opt`,
// records in `*override_noscale_conflict` (when non-NULL) whether `opt`
// already held both `noscale` and a nonzero `min_threads`.
//
// Initializes `err_buf` to empty on entry when `err_buf != NULL` and
// `err_cap > 0`. Returns false on invalid input; `err_buf` holds the error
// message without a trailing newline, or remains empty when an option syntax
// error was already printed to stdout.
bool ponyint_options_parse(int* argc, char** argv, options_t* opt,
  bool* override_noscale_conflict, char* err_buf, size_t err_cap);

// Validates CPU-independent option bounds and `override_noscale_conflict`.
// Initializes `err_buf` to empty on entry when `err_buf != NULL` and
// `err_cap > 0`, and writes an error without a trailing newline on false.
bool ponyint_options_validate(const options_t* opt,
  bool override_noscale_conflict, char* err_buf, size_t err_cap);

// Applies `cpu_count` as the default for `opt->threads`, enforces
// `opt->threads <= cpu_count`, applies `opt->noscale` to `opt->min_threads`,
// and enforces `opt->min_threads <= opt->threads`. Initializes `err_buf` to
// empty on entry when `err_buf != NULL` and `err_cap > 0`, and writes an error
// without a trailing newline on false.
bool ponyint_options_resolve_threads(options_t* opt, uint32_t cpu_count,
  char* err_buf, size_t err_cap);

PONY_EXTERN_C_END

#endif
