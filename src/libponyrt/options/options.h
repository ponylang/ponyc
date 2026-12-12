#ifndef options_options_h
#define options_options_h

#include <stdint.h>
#include <platform.h>

#define OPT_ARG_REQUIRED 1 << 0
#define OPT_ARG_OPTIONAL 1 << 1
#define OPT_ARG_NONE     1 << 2
#define OPT_ARGS_FINISH {NULL, 0, UINT32_MAX, UINT32_MAX}

#define PONYRT_TRACING_HELP \
  "  --ponytracingmode\n" \
  "                   Mode for tracing. Valid options are:\n" \
  "                       file - write trace events to file\n" \
  "                       flight_recorder - save events to a per-thread in memory\n" \
  "                                         circular buffer in case of program error\n" \
  "                                         (SIGSEGV, SIGILL, SIGBUS, SIGFPE, etc)\n" \
  "                                         when they are written out\n" \
  "                   defaults to: file\n" \
  "  --ponytracingformat\n" \
  "                   Output format for tracing in file mode. Valid options are:\n" \
  "                       json - chromium trace json format\n" \
  "                   defaults to: json\n" \
  "  --ponytracingoutput\n" \
  "                   Output file for tracing in file mode. Valid options are:\n" \
  "                       - - stdout\n" \
  "                       ~ - stderr\n" \
  "                       <STRING> - filename/path to write to\n" \
  "                   defaults to: ponytrace.json\n" \
  "  --ponytracingcategories\n" \
  "                   Tracing categories to enable. Valid categories are:\n" \
  "                       actor - basic actor events\n" \
  "                       actor_behavior - actor behavior run events\n" \
  "                       actor_gc - actor garbage collection events\n" \
  "                       actor_state_change - actor state change events\n" \
  "                       scheduler - basic scheduler events\n" \
  "                       scheduler_messaging - inter-scheduler messaging events\n" \
  "                       systematic_testing - systematic testing events\n" \
  "                       systematic_testing_details - detailed systematic testing events\n" \
  "                       runtime - runtime init, start, and shutdown events\n" \
  "                       scheduler_stealing - work-stealing success and failure events\n" \
  "                       cycle_detector - actor events for the cycle detector only\n" \
  "                   categories can be enabled by comma separated glob patterns\n" \
  "                   defaults to all categories disabled\n" \
  "  --ponytracingflightrecorderbuffer\n" \
  "                   Number of events to buffer per-thread in flight recorder mode\n" \
  "                   (will be rounded up to the nearest power of 2; min allowed is 1)\n" \
  "                   Max allowed is 2^60 on 64-bit and 2^29 on 32-bit.\n" \
  "                   Defaults to 16384.\n" \
  "  --ponytracingflightrecorderhandletermint\n" \
  "                   Also trap on SIGINT (Ctrl-C) and SIGTERM in flight recorder mode.\n" \
  "  --ponypintracingthread\n" \
  "                   Pin the tracing thread to a CPU the way scheduler threads\n" \
  "                   are pinned to CPUs. Requires `--ponypin` to be set to have\n" \
  "                   any effect.\n"

/* NOTE: if you change any of the argument help details, update the docstrings
 *       in `RuntimeOptions` in the `builtin` module to keep them in sync.
 */
#define PONYRT_HELP \
  "Runtime options for Pony programs (not for use with ponyc):\n" \
  "  --ponymaxthreads Use N scheduler threads. Defaults to the number of\n" \
  "                   cores (not hyperthreads) available.\n" \
  "                   This can't be larger than the number of cores available.\n" \
  "  --ponyminthreads Minimum number of active scheduler threads allowed.\n" \
  "                   Defaults to 0, meaning that all scheduler threads are\n" \
  "                   allowed to be suspended when no work is available.\n" \
  "                   This can't be larger than --ponymaxthreads if provided,\n" \
  "                   or the physical cores available\n" \
  "  --ponynoscale    Don't scale down the scheduler threads.\n" \
  "                   See --ponymaxthreads on how to specify the number of threads\n" \
  "                   explicitly. Can't be used with --ponyminthreads.\n" \
  "  --ponysuspendthreshold\n" \
  "                   Amount of idle time before a scheduler thread suspends\n" \
  "                   itself to minimize resource consumption (max 1000 ms,\n" \
  "                   min 1 ms).\n" \
  "                   Defaults to 1 ms.\n" \
  "                   A busy scheduler thread whose wake requests found no\n" \
  "                   work wakes a suspended thread again at most once per\n" \
  "                   64 times this value, or sooner after the thread it\n" \
  "                   woke last finds work.\n" \
  "  --ponycdinterval Run cycle detection every N ms (max 1000 ms, min 10 ms).\n" \
  "                   Defaults to 100 ms.\n" \
  "  --ponygcinitial  Defer garbage collection until an actor is using at\n" \
  "                   least 2^N bytes, where N is less than the machine's\n" \
  "                   pointer width in bits (at most 63 on 64-bit).\n" \
  "                   Defaults to 2^14.\n" \
  "  --ponygcfactor   After GC, an actor will next be GC'd at a heap memory\n" \
  "                   usage N times its current value. This is a finite\n" \
  "                   number of at least 1.0. Defaults to 2.0.\n" \
  "  --ponymemoryprofile\n" \
  "                   Trade the allocator's resident memory against throughput\n" \
  "                   on a scale from 1 to 10: 1 returns freed memory quickly\n" \
  "                   for the smallest footprint, 10 holds it for the most\n" \
  "                   throughput. Defaults to 3: the scale has little room below\n" \
  "                   it for less memory and much more above it for throughput,\n" \
  "                   so the balanced default sits low on it.\n" \
  "  --ponynoyield    Do not yield the CPU when no work is available.\n" \
  "  --ponynoblock    Do not send block messages to the cycle detector.\n" \
  "                   Turning this on with disable the cycle detector.\n" \
  "  --ponypin        Pin scheduler threads to CPU cores. The ASIO thread\n" \
  "                   can also be pinned if `--ponypinasio` is set.\n" \
  "  --ponypinasio    Pin the ASIO thread to a CPU the way scheduler\n" \
  "                   threads are pinned to CPUs. Requires `--ponypin` to\n" \
  "                   be set to have any effect.\n" \
  "  --ponypinpinnedactorthread\n" \
  "                   Pin the pinned actor thread to a CPU the way scheduler\n" \
  "                   threads are pinned to CPUs. Requires `--ponypin` to\n" \
  "                   be set to have any effect.\n" \
  "  --ponyprintstatsinterval\n" \
  "                   Print actor stats before an actor is destroyed and\n" \
  "                   print scheduler stats every X seconds (min 1).\n" \
  "                   Defaults to -1 (never).\n" \
  PONYRT_TRACING_HELP \
  "  --ponyversion    Print the version of the compiler and exit.\n" \
  "  --ponyhelp       Print the runtime usage options and exit.\n" \
  "\n" \
  "NOTE: These can be programmatically overridden. See the docstring in the\n" \
  "      `RuntimeOptions` struct in the `builtin` module.\n"

PONY_EXTERN_C_BEGIN

typedef struct opt_arg_t
{
  const char* long_opt;
  const char short_opt;
  uint32_t flag;
  uint32_t id;
} opt_arg_t;

typedef struct opt_state_t
{
  const opt_arg_t* args;

  int* argc;
  char** argv;
  char* arg_val;

  //do not touch :-)
  char* opt_start;
  char* opt_end;
  int match_type;
  int idx;
  int remove;
} opt_state_t;

void ponyint_opt_init(const opt_arg_t* args, opt_state_t* s, int* argc,
  char** argv);

/** Find the unsigned identifier of the next option.
 *
 * Special return values:
 *
 * -1 when there are no more options to process.
 * -2 when an error is detected and an error message is printed.
 */
int ponyint_opt_next(opt_state_t* s);

PONY_EXTERN_C_END

#endif
