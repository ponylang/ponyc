#include <platform.h>
#include <gtest/gtest.h>

#include <sched/start.h>
#include <tracing/tracing.h>

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace
{
struct Argv
{
  std::vector<std::vector<char>> storage;
  std::vector<char*> argv;
  int argc;

  Argv(std::initializer_list<const char*> words)
  {
    for(const char* w : words)
      storage.emplace_back(w, w + strlen(w) + 1);

    for(auto& s : storage)
      argv.push_back(s.data());

    argv.push_back(nullptr);
    argc = (int)words.size();
  }
};

struct ParseResult
{
  bool ok;
  bool override_noscale_conflict;
  std::string err;
  int remaining_argc;
  std::vector<std::string> remaining_args;
};

ParseResult run_parse(options_t& opt, std::initializer_list<const char*> words)
{
  Argv a(words);
  char err_buf[256];
  // Non-empty sentinel so a missing clear on entry leaves err non-empty.
  memset(err_buf, 'X', sizeof(err_buf) - 1);
  err_buf[sizeof(err_buf) - 1] = '\0';
  bool conflict = false;
  bool ok = ponyint_options_parse(&a.argc, a.argv.data(), &opt, &conflict,
    err_buf, sizeof(err_buf));

  ParseResult r;
  r.ok = ok;
  r.override_noscale_conflict = conflict;
  r.err = err_buf;
  r.remaining_argc = a.argc;
  if(ok)
  {
    EXPECT_EQ("", r.err);
    EXPECT_EQ(nullptr, a.argv[a.argc]);
    for(int i = 0; i < a.argc; i++)
      r.remaining_args.emplace_back(a.argv[i]);
  }
  return r;
}

bool run_validate(const options_t& opt, bool override_noscale_conflict,
  std::string& err)
{
  char err_buf[256];
  memset(err_buf, 'X', sizeof(err_buf) - 1);
  err_buf[sizeof(err_buf) - 1] = '\0';
  bool ok = ponyint_options_validate(&opt, override_noscale_conflict,
    err_buf, sizeof(err_buf));
  err = err_buf;
  if(ok)
    EXPECT_EQ("", err);
  return ok;
}

bool run_resolve_threads(options_t& opt, uint32_t cpu_count, std::string& err)
{
  char err_buf[256];
  memset(err_buf, 'X', sizeof(err_buf) - 1);
  err_buf[sizeof(err_buf) - 1] = '\0';
  bool ok = ponyint_options_resolve_threads(&opt, cpu_count,
    err_buf, sizeof(err_buf));
  err = err_buf;
  if(ok)
    EXPECT_EQ("", err);
  return ok;
}

bool run_all(options_t& opt, std::initializer_list<const char*> words,
  uint32_t cpu_count, std::string& err)
{
  ParseResult pr = run_parse(opt, words);
  if(!pr.ok)
  {
    err = pr.err;
    return false;
  }
  if(!run_validate(opt, pr.override_noscale_conflict, err))
    return false;
  return run_resolve_threads(opt, cpu_count, err);
}
}

TEST(StartOptionsTest, DefaultsAreInitialized)
{
  options_t opt;
  memset(&opt, 0xA5, sizeof(opt));
  ponyint_options_init(&opt);

  EXPECT_EQ(0u, opt.threads);
  EXPECT_EQ(0u, opt.min_threads);
  EXPECT_FALSE(opt.noscale);
  EXPECT_EQ(0u, opt.thread_suspend_threshold);
  EXPECT_EQ(100u, opt.cd_detect_interval);
  EXPECT_EQ((size_t)14, opt.gc_initial);
  EXPECT_DOUBLE_EQ(2.0, opt.gc_factor);
  EXPECT_FALSE(opt.noyield);
  EXPECT_FALSE(opt.noblock);
  EXPECT_FALSE(opt.pin);
  EXPECT_FALSE(opt.pinasio);
  EXPECT_FALSE(opt.pinpat);
  EXPECT_EQ(UINT32_MAX, opt.stats_interval);
  EXPECT_FALSE(opt.version);
  EXPECT_FALSE(opt.ponyhelp);
  EXPECT_EQ(0u, opt.memory_profile);
  EXPECT_STREQ("json", opt.tracing_format);
  EXPECT_STREQ("ponytrace.json", opt.tracing_output);
  EXPECT_STREQ("", opt.tracing_enabled_categories_patterns);
  EXPECT_STREQ("file", opt.tracing_mode);
  EXPECT_EQ((size_t)16384, opt.tracing_flight_recorder_events_size);
  EXPECT_FALSE(opt.tracing_flight_recorder_handle_term_int);
  EXPECT_FALSE(opt.pintracing);
#if defined(USE_SYSTEMATIC_TESTING)
  EXPECT_EQ(UINT64_C(0), opt.systematic_testing_seed);
#endif
}

TEST(StartOptionsTest, CdIntervalCli)
{
  options_t opt;
  std::string err;

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponycdinterval=10"}, 4, err));
  EXPECT_EQ(10u, opt.cd_detect_interval);

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponycdinterval=1000"}, 4, err));
  EXPECT_EQ(1000u, opt.cd_detect_interval);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponycdinterval=9"}, 4, err));
  EXPECT_EQ("--ponycdinterval can't be less than 10", err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponycdinterval=1001"}, 4, err));
  EXPECT_EQ("--ponycdinterval can't be more than 1000", err);
}

TEST(StartOptionsTest, CdIntervalOverride)
{
  options_t opt;
  std::string err;

  ponyint_options_init(&opt);
  opt.cd_detect_interval = 10;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  ponyint_options_init(&opt);
  opt.cd_detect_interval = 1000;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  ponyint_options_init(&opt);
  opt.cd_detect_interval = 9;
  EXPECT_FALSE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ("ponycdinterval can't be less than 10", err);

  ponyint_options_init(&opt);
  opt.cd_detect_interval = 1001;
  EXPECT_FALSE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ("ponycdinterval can't be more than 1000", err);

  ponyint_options_init(&opt);
  opt.cd_detect_interval = 5;
  EXPECT_TRUE(run_all(opt, {"prog", "--ponycdinterval=100"}, 4, err));
  EXPECT_EQ(100u, opt.cd_detect_interval);
}

TEST(StartOptionsTest, GcFactorCli)
{
  options_t opt;
  std::string err;

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponygcfactor=1.0"}, 4, err));
  EXPECT_DOUBLE_EQ(1.0, opt.gc_factor);

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponygcfactor=1e300"}, 4, err));
  EXPECT_DOUBLE_EQ(1e300, opt.gc_factor);

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponygcfactor= 1.5 "}, 4, err));
  EXPECT_DOUBLE_EQ(1.5, opt.gc_factor);

  const char* invalid[] = {
    "--ponygcfactor=0.5",
    "--ponygcfactor=inf",
    "--ponygcfactor=nan",
    "--ponygcfactor=abc",
    "--ponygcfactor=1.0x",
    "--ponygcfactor=1e400",
    "--ponygcfactor=",
    "--ponygcfactor=   "
  };
  for(const char* flag : invalid)
  {
    ponyint_options_init(&opt);
    EXPECT_FALSE(run_all(opt, {"prog", flag}, 4, err)) << flag;
    EXPECT_EQ("--ponygcfactor must be a finite number of at least 1.0", err)
      << flag;
  }
}

TEST(StartOptionsTest, GcFactorOverride)
{
  options_t opt;
  std::string err;

  ponyint_options_init(&opt);
  opt.gc_factor = 1.0;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  ponyint_options_init(&opt);
  opt.gc_factor = DBL_MAX;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  const double bad[] = {0.5, INFINITY, -INFINITY, NAN};
  for(double v : bad)
  {
    ponyint_options_init(&opt);
    opt.gc_factor = v;
    EXPECT_FALSE(run_all(opt, {"prog"}, 4, err));
    EXPECT_EQ("ponygcfactor must be a finite number of at least 1.0", err);
  }
}

TEST(StartOptionsTest, GcInitialCli)
{
  options_t opt;
  std::string err;
  const size_t limit = sizeof(size_t) * 8;

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponygcinitial=20"}, 4, err));
  EXPECT_EQ((size_t)20, opt.gc_initial);

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponygcinitial=-0"}, 4, err));
  EXPECT_EQ((size_t)0, opt.gc_initial);

  std::string max_valid = "--ponygcinitial=" + std::to_string(limit - 1);
  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", max_valid.c_str()}, 4, err));
  EXPECT_EQ(limit - 1, opt.gc_initial);

  std::string at_limit = "--ponygcinitial=" + std::to_string(limit);
  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", at_limit.c_str()}, 4, err));
  EXPECT_EQ("--ponygcinitial can't be " + std::to_string(limit) +
    " or greater", err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponygcinitial=-1"}, 4, err));
  EXPECT_EQ("--ponygcinitial can't be less than 0", err);

  // A negative number whose magnitude overflows unsigned long long is still
  // reported as below the minimum rather than too large.
  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt,
    {"prog", "--ponygcinitial=-9999999999999999999999999"}, 4, err));
  EXPECT_EQ("--ponygcinitial can't be less than 0", err);

  const char* non_whole[] = {
    "--ponygcinitial=abc",
    "--ponygcinitial=",
    "--ponygcinitial=   "
  };
  for(const char* flag : non_whole)
  {
    ponyint_options_init(&opt);
    EXPECT_FALSE(run_all(opt, {"prog", flag}, 4, err)) << flag;
    EXPECT_EQ("--ponygcinitial must be a whole number", err) << flag;
  }

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt,
    {"prog", "--ponygcinitial=99999999999999999999"}, 4, err));
  EXPECT_EQ("--ponygcinitial is too large", err);
}

TEST(StartOptionsTest, GcInitialOverride)
{
  options_t opt;
  std::string err;
  const size_t limit = sizeof(size_t) * 8;

  ponyint_options_init(&opt);
  opt.gc_initial = limit - 1;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  ponyint_options_init(&opt);
  opt.gc_initial = limit;
  EXPECT_FALSE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ("ponygcinitial is too large", err);

  ponyint_options_init(&opt);
  opt.gc_initial = SIZE_MAX;
  EXPECT_FALSE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ("ponygcinitial is too large", err);

  ponyint_options_init(&opt);
  opt.gc_initial = limit;
  EXPECT_TRUE(run_all(opt, {"prog", "--ponygcinitial=14"}, 4, err));
  EXPECT_EQ((size_t)14, opt.gc_initial);
}

TEST(StartOptionsTest, MaxThreadsAndThreadResolution)
{
  options_t opt;
  std::string err;

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ(4u, opt.threads);
  EXPECT_EQ(0u, opt.min_threads);

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponymaxthreads= 1"}, 4, err));
  EXPECT_EQ(1u, opt.threads);

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponymaxthreads=+1"}, 4, err));
  EXPECT_EQ(1u, opt.threads);

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponymaxthreads=1 "}, 4, err));
  EXPECT_EQ(1u, opt.threads);

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponymaxthreads=4"}, 4, err));
  EXPECT_EQ(4u, opt.threads);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponymaxthreads=5"}, 4, err));
  EXPECT_EQ("Can't have --ponymaxthreads > physical cores, the number of "
    "threads you'd be running with (5 > 4)", err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponymaxthreads=0"}, 4, err));
  EXPECT_EQ("--ponymaxthreads can't be less than 1", err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponymaxthreads=-1"}, 4, err));
  EXPECT_EQ("--ponymaxthreads can't be less than 1", err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponymaxthreads=99999999999"}, 4, err));
  EXPECT_EQ("--ponymaxthreads is too large", err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponymaxthreads=1x"}, 4, err));
  EXPECT_EQ("--ponymaxthreads must be a whole number", err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponymaxthreads="}, 4, err));
  EXPECT_EQ("--ponymaxthreads must be a whole number", err);
}

TEST(StartOptionsTest, MinThreadsCli)
{
  options_t opt;
  std::string err;

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponyminthreads=0"}, 4, err));
  EXPECT_EQ(0u, opt.min_threads);

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponyminthreads=4"}, 4, err));
  EXPECT_EQ(4u, opt.min_threads);
  EXPECT_EQ(4u, opt.threads);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponyminthreads=5"}, 4, err));
  EXPECT_EQ("Can't have --ponyminthreads > --ponymaxthreads (5 > 4)", err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt,
    {"prog", "--ponymaxthreads=1", "--ponyminthreads=4294967295"}, 4, err));
  EXPECT_EQ("Can't have --ponyminthreads > --ponymaxthreads (4294967295 > 1)",
    err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponyminthreads=4294967296"}, 4, err));
  EXPECT_EQ("--ponyminthreads is too large", err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponyminthreads=-1"}, 4, err));
  EXPECT_EQ("--ponyminthreads can't be less than 0", err);
}

TEST(StartOptionsTest, NoScaleCliAndOverrideInteractions)
{
  options_t opt;
  std::string err;

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponynoscale", "--ponymaxthreads=1"},
    4, err));
  EXPECT_TRUE(opt.noscale);
  EXPECT_EQ(1u, opt.threads);
  EXPECT_EQ(1u, opt.min_threads);

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponynoscale"}, 4, err));
  EXPECT_TRUE(opt.noscale);
  EXPECT_EQ(4u, opt.threads);
  EXPECT_EQ(4u, opt.min_threads);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponyminthreads=1", "--ponynoscale"},
    4, err));
  EXPECT_EQ("--ponyminthreads & --ponynoscale are mutually exclusive", err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponyminthreads=0", "--ponynoscale"},
    4, err));
  EXPECT_EQ("--ponyminthreads & --ponynoscale are mutually exclusive", err);

  ponyint_options_init(&opt);
  opt.min_threads = 1;
  EXPECT_TRUE(run_all(opt, {"prog", "--ponynoscale"}, 4, err));
  EXPECT_EQ(4u, opt.threads);
  EXPECT_EQ(4u, opt.min_threads);

  ponyint_options_init(&opt);
  opt.noscale = true;
  EXPECT_FALSE(run_all(opt, {"prog", "--ponyminthreads=1"}, 4, err));
  EXPECT_EQ("--ponyminthreads & --ponynoscale are mutually exclusive", err);

  ponyint_options_init(&opt);
  opt.noscale = true;
  opt.threads = 1;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ(1u, opt.threads);
  EXPECT_EQ(1u, opt.min_threads);

  ponyint_options_init(&opt);
  opt.noscale = true;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ(4u, opt.threads);
  EXPECT_EQ(4u, opt.min_threads);

  ponyint_options_init(&opt);
  opt.noscale = true;
  opt.min_threads = 0;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ(4u, opt.min_threads);

  ponyint_options_init(&opt);
  opt.noscale = true;
  opt.min_threads = 1;
  ParseResult pr = run_parse(opt, {"prog"});
  ASSERT_TRUE(pr.ok);
  EXPECT_TRUE(pr.override_noscale_conflict);
  EXPECT_FALSE(run_validate(opt, pr.override_noscale_conflict, err));
  EXPECT_EQ("ponyminthreads & ponynoscale are mutually exclusive", err);
}

TEST(StartOptionsTest, MemoryProfileCliAndOverride)
{
  options_t opt;
  std::string err;

  struct
  {
    const char* flag;
    uint32_t expected;
  } valid[] = {
    {"--ponymemoryprofile=1", 1u},
    {"--ponymemoryprofile=5", 5u},
    {"--ponymemoryprofile=10", 10u}
  };
  for(const auto& c : valid)
  {
    ponyint_options_init(&opt);
    EXPECT_TRUE(run_all(opt, {"prog", c.flag}, 4, err)) << c.flag;
    EXPECT_EQ(c.expected, opt.memory_profile) << c.flag;
  }

  for(const char* flag : {"--ponymemoryprofile=0", "--ponymemoryprofile=11"})
  {
    ponyint_options_init(&opt);
    EXPECT_FALSE(run_all(opt, {"prog", flag}, 4, err)) << flag;
    EXPECT_EQ("--ponymemoryprofile must be between 1 and 10", err) << flag;
  }

  ponyint_options_init(&opt);
  opt.memory_profile = 0;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  ponyint_options_init(&opt);
  opt.memory_profile = 1;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  ponyint_options_init(&opt);
  opt.memory_profile = 10;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  ponyint_options_init(&opt);
  opt.memory_profile = 11;
  EXPECT_FALSE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ("ponymemoryprofile must be between 1 and 10", err);

  ponyint_options_init(&opt);
  opt.memory_profile = 11;
  EXPECT_TRUE(run_all(opt, {"prog", "--ponymemoryprofile=5"}, 4, err));
  EXPECT_EQ(5u, opt.memory_profile);
}

TEST(StartOptionsTest, PrintStatsIntervalCliAndOverride)
{
  options_t opt;
  std::string err;

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponyprintstatsinterval=1"}, 4, err));
  EXPECT_EQ(1u, opt.stats_interval);

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponyprintstatsinterval=4294967295"},
    4, err));
  EXPECT_EQ(UINT32_MAX, opt.stats_interval);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponyprintstatsinterval=4294967296"},
    4, err));
  EXPECT_EQ("--ponyprintstatsinterval is too large", err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponyprintstatsinterval=0"}, 4, err));
  EXPECT_EQ("--ponyprintstatsinterval can't be less than 1 second", err);

  ponyint_options_init(&opt);
  opt.stats_interval = 1;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  ponyint_options_init(&opt);
  opt.stats_interval = UINT32_MAX;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  ponyint_options_init(&opt);
  opt.stats_interval = 0;
  EXPECT_FALSE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ("ponyprintstatsinterval can't be less than 1 second", err);
}

TEST(StartOptionsTest, SuspendThresholdCliAndOverride)
{
  options_t opt;
  std::string err;

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponysuspendthreshold=1"}, 4, err));
  EXPECT_EQ(1u, opt.thread_suspend_threshold);

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponysuspendthreshold=1000"}, 4, err));
  EXPECT_EQ(1000u, opt.thread_suspend_threshold);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponysuspendthreshold=0"}, 4, err));
  EXPECT_EQ("--ponysuspendthreshold can't be less than 1", err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponysuspendthreshold=1001"}, 4, err));
  EXPECT_EQ("--ponysuspendthreshold can't be more than 1000", err);

  ponyint_options_init(&opt);
  opt.thread_suspend_threshold = 0;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  ponyint_options_init(&opt);
  opt.thread_suspend_threshold = 1000;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  ponyint_options_init(&opt);
  opt.thread_suspend_threshold = 1001;
  EXPECT_FALSE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ("ponysuspendthreshold can't be more than 1000", err);
}

TEST(StartOptionsTest, TracingFlightRecorderBufferCliAndOverride)
{
  options_t opt;
  std::string err;
  const size_t max_events = ((SIZE_MAX >> 1) / sizeof(void*)) + 1;
  ASSERT_EQ(max_events, ponyint_tracing_max_flight_recorder_events());

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponytracingflightrecorderbuffer=1"},
    4, err));
  EXPECT_EQ((size_t)1, opt.tracing_flight_recorder_events_size);

  std::string max_flag =
    "--ponytracingflightrecorderbuffer=" + std::to_string(max_events);
  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", max_flag.c_str()}, 4, err));
  EXPECT_EQ(max_events, opt.tracing_flight_recorder_events_size);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponytracingflightrecorderbuffer=0"},
    4, err));
  EXPECT_EQ("--ponytracingflightrecorderbuffer can't be less than 1", err);

  std::string over_flag =
    "--ponytracingflightrecorderbuffer=" + std::to_string(max_events + 1);
  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", over_flag.c_str()}, 4, err));
  EXPECT_EQ("--ponytracingflightrecorderbuffer is too large", err);

  ponyint_options_init(&opt);
  opt.tracing_flight_recorder_events_size = 1;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  ponyint_options_init(&opt);
  opt.tracing_flight_recorder_events_size = max_events;
  EXPECT_TRUE(run_all(opt, {"prog"}, 4, err));

  ponyint_options_init(&opt);
  opt.tracing_flight_recorder_events_size = 0;
  EXPECT_FALSE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ("ponytracingflightrecorderbuffer can't be less than 1", err);

  ponyint_options_init(&opt);
  opt.tracing_flight_recorder_events_size = max_events + 1;
  EXPECT_FALSE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ("ponytracingflightrecorderbuffer is too large", err);

  ponyint_options_init(&opt);
  opt.tracing_flight_recorder_events_size = SIZE_MAX;
  EXPECT_FALSE(run_all(opt, {"prog"}, 4, err));
  EXPECT_EQ("ponytracingflightrecorderbuffer is too large", err);
}

TEST(StartOptionsTest, FlagsStringsAndArgvStripping)
{
  options_t opt;
  ponyint_options_init(&opt);

  // Keep Argv alive while inspecting string fields in opt, which point into
  // argv storage.
  Argv a({
    "prog",
    "--ponytracingoutput", "-",
    "--ponytracingformat=custom",
    "--ponytracingcategories=actor*",
    "--ponytracingmode=flight_recorder",
    "--ponytracingflightrecorderhandletermint",
    "--ponypintracingthread",
    "--ponynoyield",
    "--ponynoblock",
    "--ponypin",
    "--ponypinasio",
    "--ponypinpinnedactorthread",
    "--ponyversion",
    "--ponyhelp",
    "--user-flag",
    "positional"
  });
  char err_buf[256];
  memset(err_buf, 'X', sizeof(err_buf));
  bool conflict = false;
  ASSERT_TRUE(ponyint_options_parse(&a.argc, a.argv.data(), &opt, &conflict,
    err_buf, sizeof(err_buf)));
  EXPECT_FALSE(conflict);
  EXPECT_STREQ("", err_buf);
  EXPECT_STREQ("-", opt.tracing_output);
  EXPECT_STREQ("custom", opt.tracing_format);
  EXPECT_STREQ("actor*", opt.tracing_enabled_categories_patterns);
  EXPECT_STREQ("flight_recorder", opt.tracing_mode);
  EXPECT_TRUE(opt.tracing_flight_recorder_handle_term_int);
  EXPECT_TRUE(opt.pintracing);
  EXPECT_TRUE(opt.noyield);
  EXPECT_TRUE(opt.noblock);
  EXPECT_TRUE(opt.pin);
  EXPECT_TRUE(opt.pinasio);
  EXPECT_TRUE(opt.pinpat);
  EXPECT_TRUE(opt.version);
  EXPECT_TRUE(opt.ponyhelp);

  ASSERT_EQ(3, a.argc);
  EXPECT_EQ(nullptr, a.argv[a.argc]);
  EXPECT_STREQ("prog", a.argv[0]);
  EXPECT_STREQ("--user-flag", a.argv[1]);
  EXPECT_STREQ("positional", a.argv[2]);
}

TEST(StartOptionsTest, TokenizerErrorLeavesErrBufEmpty)
{
  options_t opt;

  ponyint_options_init(&opt);
  ParseResult unknown = run_parse(opt, {"prog", "--ponynotarealoption"});
  EXPECT_FALSE(unknown.ok);
  EXPECT_EQ("", unknown.err);

  ponyint_options_init(&opt);
  ParseResult missing_val = run_parse(opt, {"prog", "--ponymaxthreads"});
  EXPECT_FALSE(missing_val.ok);
  EXPECT_EQ("", missing_val.err);
}

TEST(StartOptionsTest, NullAndZeroErrorBufferAreSafe)
{
  options_t opt;
  ponyint_options_init(&opt);
  Argv a({"prog", "--ponymaxthreads=0"});
  EXPECT_FALSE(ponyint_options_parse(&a.argc, a.argv.data(), &opt, nullptr,
    nullptr, 0));

  ponyint_options_init(&opt);
  opt.cd_detect_interval = 9;
  char tiny[1] = {'Z'};
  EXPECT_FALSE(ponyint_options_validate(&opt, false, nullptr, 0));
  EXPECT_FALSE(ponyint_options_validate(&opt, false, tiny, 0));
  EXPECT_EQ('Z', tiny[0]);

  ponyint_options_init(&opt);
  opt.threads = 5;
  EXPECT_FALSE(ponyint_options_resolve_threads(&opt, 4, nullptr, 0));
}

#if defined(USE_SYSTEMATIC_TESTING)
TEST(StartOptionsTest, SystematicTestingSeedCli)
{
  options_t opt;
  std::string err;

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt, {"prog", "--ponysystematictestingseed=1"}, 4, err));
  EXPECT_EQ(UINT64_C(1), opt.systematic_testing_seed);

  ponyint_options_init(&opt);
  EXPECT_TRUE(run_all(opt,
    {"prog", "--ponysystematictestingseed=18446744073709551615"}, 4, err));
  EXPECT_EQ(UINT64_MAX, opt.systematic_testing_seed);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt, {"prog", "--ponysystematictestingseed=0"},
    4, err));
  EXPECT_EQ("--ponysystematictestingseed can't be less than 1", err);

  ponyint_options_init(&opt);
  EXPECT_FALSE(run_all(opt,
    {"prog", "--ponysystematictestingseed=18446744073709551616"}, 4, err));
  EXPECT_EQ("--ponysystematictestingseed is too large", err);
}
#endif
