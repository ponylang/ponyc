#include "genexe.h"
#include "genmutate.h"
#include "gencshim.h"
#include "genexport.h"
#include "gencall.h"
#include "genfun.h"
#include "gentrace.h"
#include "genname.h"
#include "genobj.h"
#include "genopt.h"
#include "gensplit.h"
#include "genprim.h"
#include "../pass/timing.h"
#include "../reach/paint.h"
#include "../reach/reach.h"
#include "../ast/error.h"
#include "../ast/printbuf.h"
#include "../ast/stringtab.h"
#include "../pkg/package.h"
#include "../pkg/program.h"
#include "pony_sections_ld.h"
#include "../plugin/plugin.h"
#include "../type/assemble.h"
#include "../type/lookup.h"
#include "../type/subtype.h"
#include "../../libponyrt/mem/pool.h"
#include "../../common/create_file.h"
#include "../../common/link_options.h"
#include "../../common/paths.h"
#include "../../common/ponylink_job.h"
#include "../../common/run_command.h"
#include "../ponyc.h"
#include "ponyassert.h"
#include <errno.h>
#include <string.h>
#if defined(__GLIBC__)
#  include <malloc.h>
#endif

#include <llvm-c/Linker.h>
#include "llvm_config_begin.h"
#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/TargetParser/Triple.h>
#include "llvm_config_end.h"
#include <vector>
#include <string>
#include <errno.h>

#ifdef PLATFORM_IS_POSIX_BASED
#  include <unistd.h>
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <sys/wait.h>
#  include <dirent.h>
#  include <spawn.h>
#  include <clang/Basic/DarwinSDKInfo.h>
#  include <llvm/Support/VirtualFileSystem.h>
#endif

#if defined(PONY_SANITIZER)
// Generated at configure time (top-level CMakeLists.txt, PONY_SANITIZERS_ENABLED
// block): the sanitizer runtime link fragment captured from the compiler driver.
// Exists only in sanitizer builds, so the include is guarded to match.
#  include "sanitizer_link_args.h"
#endif

#if defined(PONY_COVERAGE)
// Generated at configure time (top-level CMakeLists.txt, coverage capture block):
// the coverage runtime (libgcov) link fragment captured from the compiler
// driver. Exists only in gcc coverage builds, so the include is guarded to match.
#  include "coverage_link_args.h"
#endif

#define STR(x) STR2(x)
#define STR2(x) #x

static LLVMValueRef create_main(compile_t* c, reach_type_t* t,
  LLVMValueRef ctx)
{
  // Create the main actor and become it.
  LLVMValueRef args[3];
  args[0] = ctx;
  args[1] = codegen_resolve_global(c, ((compile_type_t*)t->c_type)->desc);
  args[2] = LLVMConstInt(c->i1, 0, false);
  LLVMValueRef actor = gencall_runtime(c, "pony_create", args, 3, "");

  args[0] = ctx;
  args[1] = actor;
  gencall_runtime(c, "ponyint_become", args, 2, "");

  return actor;
}

static LLVMValueRef make_lang_features_init(compile_t* c)
{
  char* triple = c->opt->triple;

  LLVMTypeRef boolean;

  if(target_is_ppc(triple) && target_is_ilp32(triple) &&
    target_is_macosx(triple))
    boolean = c->i32;
  else
    boolean = c->i8;

  LLVMTypeRef f_params[1];
  f_params[0] = boolean;

  LLVMTypeRef lfi_type = LLVMStructTypeInContext(c->context, f_params, 1,
    false);

  LLVMBasicBlockRef this_block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef entry_block = LLVMGetEntryBasicBlock(codegen_fun(c));
  LLVMValueRef inst = LLVMGetFirstInstruction(entry_block);

  if(inst != NULL)
    LLVMPositionBuilderBefore(c->builder, inst);
  else
    LLVMPositionBuilderAtEnd(c->builder, entry_block);

  LLVMValueRef lfi_object = LLVMBuildAlloca(c->builder, lfi_type, "");

  LLVMPositionBuilderAtEnd(c->builder, this_block);

  LLVMValueRef field = LLVMBuildStructGEP2(c->builder, lfi_type, lfi_object, 0,
    "");
  LLVMBuildStore(c->builder, LLVMConstInt(boolean, 1, false), field);

  return lfi_object;
}

LLVMValueRef gen_main(compile_t* c, reach_type_t* t_main, reach_type_t* t_env)
{
  LLVMTypeRef params[3];
  params[0] = c->i32;
  params[1] = c->ptr;
  params[2] = c->ptr;

  LLVMTypeRef ftype = LLVMFunctionType(c->i32, params, 3, false);
  LLVMValueRef func = LLVMAddFunction(c->module, "main", ftype);

  codegen_startfun(c, func, NULL, NULL, NULL, false);

  LLVMBasicBlockRef start_fail_block = codegen_block(c, "start_fail");
  LLVMBasicBlockRef post_block = codegen_block(c, "post");

  LLVMValueRef args[5];
  args[0] = LLVMGetParam(func, 0);
  LLVMSetValueName(args[0], "argc");

  args[1] = LLVMGetParam(func, 1);
  LLVMSetValueName(args[1], "argv");

  args[2] = LLVMGetParam(func, 2);
  LLVMSetValueName(args[2], "envp");

  // Must precede pony_init — the runtime reads pony_mutate_enabled during init.
  if(c->opt->mutate)
  {
    LLVMBuildStore(c->builder, LLVMConstInt(c->i32, 1, false),
      c->mutate_enabled);

    LLVMValueRef cov_args[1];
    cov_args[0] = LLVMConstInt(c->i32, c->mutate.next_coverage_id, false);
    gencall_runtime(c, "pony_coverage_init", cov_args, 1, "");
  }

  // Initialise the pony runtime with argc and argv, getting a new argc.
  args[0] = gencall_runtime(c, "pony_init", args, 2, "argc");

  // Create the main actor and become it.
  LLVMValueRef ctx = gencall_runtime(c, "pony_ctx", NULL, 0, "");
  codegen_setctx(c, ctx);
  LLVMValueRef main_actor = create_main(c, t_main, ctx);

  // Create an Env on the main actor's heap.
  reach_method_t* m = reach_method(t_env, TK_NONE, c->str__create, NULL, c->opt);

  LLVMValueRef env_args[4];
  env_args[0] = gencall_alloc(c, t_env, NULL);
  env_args[1] = args[0];
  env_args[2] = args[1];
  env_args[3] = args[2];
  LLVMValueRef env_create_fn = codegen_resolve_function(c,
    ((compile_method_t*)m->c_method)->func);
  codegen_call(c, LLVMGlobalGetValueType(env_create_fn),
    env_create_fn, env_args, 4, true);
  LLVMValueRef env = env_args[0];

  // Run primitive initialisers using the main actor's heap.
  if(c->primitives_init != NULL)
    LLVMBuildCall2(c->builder, LLVMGlobalGetValueType(c->primitives_init),
      c->primitives_init, NULL, 0, "");

  // Create a type for the message.
  LLVMTypeRef f_params[4];
  f_params[0] = c->i32;
  f_params[1] = c->i32;
  f_params[2] = c->ptr;
  f_params[3] = LLVMTypeOf(env);
  LLVMTypeRef msg_type = LLVMStructTypeInContext(c->context, f_params, 4,
    false);

  // Allocate the message, setting its size and ID.
  uint32_t index = reach_vtable_index(t_main, c->str_create, c->opt);
  size_t msg_size = (size_t)LLVMABISizeOfType(c->target_data, msg_type);
  args[0] = LLVMConstInt(c->i32, ponyint_pool_index(msg_size), false);
  args[1] = LLVMConstInt(c->i32, index, false);
  LLVMValueRef msg = gencall_runtime(c, "pony_alloc_msg", args, 2, "");
  LLVMValueRef msg_ptr = msg;

  // Set the message contents.
  LLVMValueRef env_ptr = LLVMBuildStructGEP2(c->builder, msg_type, msg_ptr, 3,
    "");
  LLVMBuildStore(c->builder, env, env_ptr);

  // Trace the message. Pass a null destination: the bootstrap send is not a
  // self-send, so no object should be pinned for it.
  args[0] = ctx;
  args[1] = LLVMConstNull(c->ptr);
  gencall_runtime(c, "pony_gc_send", args, 2, "");

  gentrace_known(c, ctx, env, t_env, PONY_TRACE_IMMUTABLE);

  args[0] = ctx;
  gencall_runtime(c, "pony_send_done", args, 1, "");

  // Send the message.
  args[0] = ctx;
  args[1] = main_actor;
  args[2] = msg;
  args[3] = msg;
  args[4] = LLVMConstInt(c->i1, 1, false);
  gencall_runtime(c, "pony_sendv_single", args, 5, "");

  // unbecome the main actor before starting the runtime to set sched->ctx.current = NULL
  args[0] = ctx;
  args[1] = LLVMConstNull(c->ptr);
  gencall_runtime(c, "ponyint_become", args, 2, "");

  // Start the runtime. The arg count and types here must match libponyrt's
  // pony_start and the prototype in codegen.c.
  args[0] = LLVMConstNull(c->ptr);
  args[1] = make_lang_features_init(c);
  LLVMValueRef start_success = gencall_runtime(c, "pony_start", args, 2, "");

  LLVMBuildCondBr(c->builder, start_success, post_block, start_fail_block);

  LLVMPositionBuilderAtEnd(c->builder, start_fail_block);

  const char error_msg_str[] = "Error: couldn't start runtime!";

  args[0] = codegen_string(c, error_msg_str, sizeof(error_msg_str) - 1);
  gencall_runtime(c, "puts", args, 1, "");
  LLVMBuildBr(c->builder, post_block);

  LLVMPositionBuilderAtEnd(c->builder, post_block);

  // Run primitive finalisers. We create a new main actor as a context to run
  // the finalisers in, but we do not initialise or schedule it.
  if(c->primitives_final != NULL)
  {
    LLVMValueRef final_actor = create_main(c, t_main, ctx);
    LLVMBuildCall2(c->builder, LLVMGlobalGetValueType(c->primitives_final),
      c->primitives_final, NULL, 0, "");
    args[0] = final_actor;
    gencall_runtime(c, "ponyint_destroy", args, 1, "");
  }

  args[0] = ctx;
  args[1] = LLVMConstNull(c->ptr);
  gencall_runtime(c, "ponyint_become", args, 2, "");

  LLVMValueRef rc = gencall_runtime(c, "pony_get_exitcode", NULL, 0, "");
  LLVMValueRef minus_one = LLVMConstInt(c->i32, (unsigned long long)-1, true);
  rc = LLVMBuildSelect(c->builder, start_success, rc, minus_one, "");

  if(c->opt->mutate)
  {
    LLVMValueRef argv_param = LLVMGetParam(func, 1);
    LLVMValueRef argv0 = LLVMBuildLoad2(c->builder, c->ptr,
      argv_param, "argv0");
    LLVMValueRef cov_args[1];
    cov_args[0] = argv0;
    gencall_runtime(c, "pony_coverage_write", cov_args, 1, "");
  }

  // Return the runtime exit code.
  genfun_build_ret(c, rc);

  codegen_finishfun(c);

  // External linkage for main().
  LLVMSetLinkage(func, LLVMExternalLinkage);

  return func;
}

// The input files of one executable's link and what happens to them once the
// linker finishes. On POSIX hosts ponylink does that work (see
// src/common/ponylink_job.h), so the compiler can be gone by then.
struct link_inputs_t
{
  const char** bc_files = NULL;
  size_t bc_count = 0;
  // The program's C shim objects are removed after a successful link.
  ast_t* program = NULL;
  // POSIX with --mutate: the mutation info is written to mutate_tmp before
  // the link and renamed to mutate_final after a successful one. NULL
  // otherwise.
  const char* mutate_tmp = NULL;
  const char* mutate_final = NULL;
  // A linker script the compiler wrote for this link, removed once the link
  // finishes. NULL if there is none.
  const char* linker_script = NULL;
};

// A link ponylink will run with `--ponyc-job`, either now as the compiler's
// child or, handed off, as a child of ponyc (the driver).
struct link_job_t
{
  // ponylink's path.
  std::string ponylink;
  pony_link_options_t options;
};

// The lld args file holds one argument per line, so an argument containing a
// line break would read back as extra arguments.
static bool has_line_break(const char* s)
{
  return strpbrk(s, "\r\n") != NULL;
}

#ifdef PLATFORM_IS_POSIX_BASED
static const char* elf_emulation(compile_t* c)
{
  llvm::Triple triple(c->opt->triple);

  // FreeBSD: the _fbsd suffix makes lld set ELFOSABI_FREEBSD. ponyc supports
  // x86-64 only on FreeBSD; other arches return NULL so the link errors
  // cleanly rather than producing a mis-branded binary.
  if(target_is_freebsd(c->opt->triple))
  {
    switch(triple.getArch())
    {
      case llvm::Triple::x86_64: return "elf_x86_64_fbsd";
      default: return NULL;
    }
  }

  // DragonFly: no OSABI suffix exists in lld for DragonFly and DragonFly's
  // kernel accepts ELFOSABI_NONE binaries (existing system binaries are
  // stamped that way). ponyc supports x86-64 only; explicit NULL for other
  // arches prevents non-x86 DragonFly from falling through to the default
  // Linux-style switch below.
  if(target_is_dragonfly(c->opt->triple))
  {
    switch(triple.getArch())
    {
      case llvm::Triple::x86_64: return "elf_x86_64";
      default: return NULL;
    }
  }

  // OpenBSD: `_obsd` suffix tells lld's parseEmulation to set
  // ctx.arg.osabi = ELFOSABI_OPENBSD on the output, which gates emission
  // of OpenBSD-specific program headers (PT_OPENBSD_RANDOMIZE,
  // PT_OPENBSD_MUTABLE, PT_OPENBSD_SYSCALLS) and is what the OpenBSD
  // kernel uses to enable per-binary security features (random retguard
  // cookies, syscall pinning). Stock lld doesn't ship the `_obsd` suffix;
  // ponyc adds it via the lld-openbsd-section-merge.diff patch in
  // lib/llvm/patches, modeled on lld's existing `_fbsd` handling. The
  // alternative path of letting lld infer osabi from input objects only
  // fires when `-m` is absent (Driver.cpp inferMachineType bails when
  // ekind is already set), so the brand must come from the emulation
  // string.
  //
  // ponyc supports x86-64 only on OpenBSD; explicit NULL on other arches
  // errors cleanly rather than mis-branding.
  if(target_is_openbsd(c->opt->triple))
  {
    switch(triple.getArch())
    {
      case llvm::Triple::x86_64: return "elf_x86_64_obsd";
      default: return NULL;
    }
  }

  switch(triple.getArch())
  {
    case llvm::Triple::x86_64: return "elf_x86_64";
    case llvm::Triple::aarch64: return "aarch64linux";
    case llvm::Triple::riscv64: return "elf64lriscv";
    case llvm::Triple::riscv32: return "elf32lriscv";
    case llvm::Triple::x86: return "elf_i386";
    case llvm::Triple::arm:
    case llvm::Triple::thumb: return "armelf_linux_eabi";
    default: return NULL;
  }
}

static bool file_exists(const char* path)
{
  struct stat st;
  return stat(path, &st) == 0;
}

const char* dynamic_linker_path(pass_opt_t* opt)
{
  // A BSD target's loader is at a fixed path, whatever the C library or the
  // Nix environment.
  if(target_is_bsd(opt->triple))
    return target_dynamic_linker(opt, false);

  // On NixOS the loader is in the Nix store, not at the FHS path
  // target_dynamic_linker returns. Use the path the Nix environment records
  // when the Nix toolchain builds for the target.
  nixenv_t nix;
  if(nixenv_probe_target(opt, &nix) && nix.dynamic_linker != NULL)
    return nix.dynamic_linker;

  return target_dynamic_linker(opt, target_libc_is_musl(opt));
}

// Match a directory name's architecture prefix against arch_prefix. A plain
// strncmp suffices for most architectures (x86_64- matches x86_64-linux-gnu,
// arm- matches arm-linux-gnueabihf, etc.). 32-bit x86 is the exception: i386,
// i486, i586 and i686 name the same architecture, and the triple and the GCC
// install directory may use different ones, so any i[3-6]86- prefix matches
// any other.
static bool arch_prefix_matches(const char* dirname, const char* arch_prefix,
  size_t prefix_len)
{
  if(prefix_len >= 5
    && arch_prefix[0] == 'i'
    && arch_prefix[2] == '8' && arch_prefix[3] == '6'
    && arch_prefix[4] == '-')
  {
    return dirname[0] == 'i'
      && dirname[1] >= '3' && dirname[1] <= '6'
      && dirname[2] == '8' && dirname[3] == '6'
      && dirname[4] == '-';
  }

  return strncmp(dirname, arch_prefix, prefix_len) == 0;
}

static uint16_t expected_elf_machine(char* target_triple)
{
  llvm::Triple triple(target_triple);

  switch(triple.getArch())
  {
    case llvm::Triple::x86_64:  return 62;   // EM_X86_64
    case llvm::Triple::aarch64: return 183;  // EM_AARCH64
    case llvm::Triple::riscv64: return 243;  // EM_RISCV
    case llvm::Triple::x86:     return 3;    // EM_386
    case llvm::Triple::riscv32: return 243;  // EM_RISCV
    case llvm::Triple::arm:
    case llvm::Triple::thumb:   return 40;   // EM_ARM
    default:                    return 0;
  }
}

// The e_machine of the ELF object at path, or -1 when path isn't a readable
// ELF object.
static int elf_machine(const char* path)
{
  FILE* f = fopen(path, "rb");
  if(f == NULL)
    return -1;

  unsigned char hdr[20];
  if(fread(hdr, 1, 20, f) < 20)
  {
    fclose(f);
    return -1;
  }
  fclose(f);

  // Verify ELF magic.
  if(hdr[0] != 0x7f || hdr[1] != 'E' || hdr[2] != 'L' || hdr[3] != 'F')
    return -1;

  // e_machine is at offset 18, 2 bytes, in the ELF header's native
  // byte order. hdr[5] == 1 means little-endian, 2 means big-endian.
  if(hdr[5] == 1)
    return (int)hdr[18] | ((int)hdr[19] << 8);

  return ((int)hdr[18] << 8) | (int)hdr[19];
}

static bool elf_matches_target(const char* path, uint16_t target_machine)
{
  // If we can't determine the architecture, accept the file.
  if(target_machine == 0)
    return true;

  return elf_machine(path) == (int)target_machine;
}

// The standard sysroot library directories, in search order, where a target's
// libc startup objects and shared libraries live, including non-usr-merged
// layouts where /lib/<triple> and /usr/lib/<triple> are distinct directories.
// The lib64 entries cover Fedora/RHEL and other distros that place 64-bit
// objects in /usr/lib64 rather than /usr/lib/<triple> or /usr/lib.
static void libc_lib_dirs(const char* sysroot, const char* sys_triple,
  strtable_t* strtab, const char* candidates[6])
{
  char buf[PATH_MAX];

  snprintf(buf, sizeof(buf), "%s/usr/lib/%s", sysroot, sys_triple);
  candidates[0] = stringtab(strtab, buf);

  snprintf(buf, sizeof(buf), "%s/usr/lib", sysroot);
  candidates[1] = stringtab(strtab, buf);

  snprintf(buf, sizeof(buf), "%s/lib/%s", sysroot, sys_triple);
  candidates[2] = stringtab(strtab, buf);

  snprintf(buf, sizeof(buf), "%s/lib", sysroot);
  candidates[3] = stringtab(strtab, buf);

  snprintf(buf, sizeof(buf), "%s/usr/lib64", sysroot);
  candidates[4] = stringtab(strtab, buf);

  snprintf(buf, sizeof(buf), "%s/lib64", sysroot);
  candidates[5] = stringtab(strtab, buf);
}

static const char* find_libc_crt_dir(const char* sysroot,
  const char* sys_triple, uint16_t target_machine, pass_opt_t* opt)
{
  // Per candidate directory, try crt1.o first (Linux/FreeBSD/DragonFly), then
  // crt0.o (OpenBSD, which has no crt1.o at all). The sentinel is validated
  // against the target architecture via elf_matches_target. On multilib hosts
  // (e.g. an x86_64 system with glibc-devel.i686 installed) /usr/lib/crt1.o is
  // the 32-bit object while /usr/lib64/crt1.o is the 64-bit one -- without arch
  // validation the search would return /usr/lib and the link would fail later
  // inside LLD with an arch-mismatch error. Validating the sentinel alone is
  // sufficient because the multilib/per-OS layouts ship matched sets of startup
  // objects in each directory.
  const char* candidates[6];
  libc_lib_dirs(sysroot, sys_triple, opt->strtab, candidates);

  static const char* sentinels[] = { "crt1.o", "crt0.o" };
  char buf[PATH_MAX];

  for(size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++)
  {
    for(size_t j = 0; j < sizeof(sentinels) / sizeof(sentinels[0]); j++)
    {
      snprintf(buf, sizeof(buf), "%s/%s", candidates[i], sentinels[j]);
      if(file_exists(buf) && elf_matches_target(buf, target_machine))
        return candidates[i];
    }
  }

  // Nix fallback: CRT objects live under /nix/store paths exposed via
  // NIX_LDFLAGS -L dirs.
  nixenv_t nix;
  if(nixenv_probe_target(opt, &nix))
  {
    for(size_t i = 0; i < nix.lib_dir_count; i++)
    {
      for(size_t j = 0; j < sizeof(sentinels) / sizeof(sentinels[0]); j++)
      {
        snprintf(buf, sizeof(buf), "%s/%s", nix.lib_dirs[i], sentinels[j]);
        if(file_exists(buf) && elf_matches_target(buf, target_machine))
          return nix.lib_dirs[i];
      }
    }
  }

  return NULL;
}

// True if path is glibc's libc.so.6. Alpine's gcompat installs a libc.so.6
// that links to libgcompat.so.0, a glibc shim over musl, and older Alpine
// releases link it to musl's loader, so the name alone doesn't say the C
// library is glibc.
static bool is_glibc_libc_so(const char* path)
{
  if(!file_exists(path))
    return false;

  // file_exists follows links, so a dangling link never gets here. When
  // realpath fails for another reason, treat the file as glibc's.
  char resolved[PATH_MAX];
  if(realpath(path, resolved) == NULL)
    return true;

  const char* name = strrchr(resolved, '/');
  name = (name != NULL) ? name + 1 : resolved;

  static const char gcompat[] = "libgcompat";
  return (strncmp(name, gcompat, sizeof(gcompat) - 1) != 0) &&
    (strstr(name, "musl") == NULL);
}

typedef enum libc_found_t
{
  LIBC_NONE_FOUND,
  LIBC_GLIBC_FOUND,
  LIBC_MUSL_FOUND
} libc_found_t;

// The C library that dirs hold. A glibc libc.so.6 in any of them makes the
// result glibc, whatever musl loader they hold. musl_loader is the file name
// of musl's loader for the target, or NULL when ponyc knows none.
static libc_found_t libc_in_dirs(const char* const* dirs, size_t count,
  const char* musl_loader)
{
  char buf[PATH_MAX];

  for(size_t i = 0; i < count; i++)
  {
    snprintf(buf, sizeof(buf), "%s/libc.so.6", dirs[i]);
    if(is_glibc_libc_so(buf))
      return LIBC_GLIBC_FOUND;
  }

  if(musl_loader == NULL)
    return LIBC_NONE_FOUND;

  for(size_t i = 0; i < count; i++)
  {
    snprintf(buf, sizeof(buf), "%s/%s", dirs[i], musl_loader);
    if(file_exists(buf))
      return LIBC_MUSL_FOUND;
  }

  return LIBC_NONE_FOUND;
}

// True if the C library a default-triple build links is musl. A host can have
// both C libraries: a distribution's musl package installs musl's loader next
// to glibc. The result is glibc then, and also when neither is found, as
// LLVM's default triple names glibc.
static bool linked_libc_is_musl(pass_opt_t* opt)
{
  // Probe every standard library directory, not just the one holding the crt
  // objects, so a layout that keeps libc.so.6 in /lib/<triple> and crt1.o in
  // /usr/lib/<triple> reads as glibc.
  const char* sys_triple = system_triple(opt);
  const char* sysroot =
    (opt->sysroot != NULL && opt->sysroot[0] != '\0') ? opt->sysroot : "";

  const char* candidates[6];
  libc_lib_dirs(sysroot, sys_triple, opt->strtab, candidates);

  const char* loader = target_dynamic_linker(opt, true);
  const char* musl_loader = NULL;
  if(loader != NULL)
  {
    musl_loader = strrchr(loader, '/');
    musl_loader = (musl_loader != NULL) ? musl_loader + 1 : loader;
  }

  libc_found_t found = libc_in_dirs(candidates,
    sizeof(candidates) / sizeof(candidates[0]), musl_loader);

  // On NixOS the C library is under /nix/store, not in the standard
  // directories. This runs only when no --triple was given, so the build is
  // native and nixenv_probe needs no target check. The Nix environment
  // describes the build machine, so it doesn't override a C library found in
  // a --sysroot.
  bool sysroot_decides = (sysroot[0] != '\0') && (found != LIBC_NONE_FOUND);
  nixenv_t nix;
  if((found != LIBC_GLIBC_FOUND) && !sysroot_decides &&
    nixenv_probe(&nix, opt->strtab))
  {
    libc_found_t nix_found = libc_in_dirs(nix.lib_dirs, nix.lib_dir_count,
      musl_loader);

    if(nix_found != LIBC_NONE_FOUND)
      found = nix_found;
  }

  return found == LIBC_MUSL_FOUND;
}

// True if dir is one of the directories that hold ponyc's own runtime.
// Directories are compared by identity, so "." or a symlinked spelling of the
// compiler's directory still counts.
static bool is_own_runtime_dir(pass_opt_t* opt, const char* dir)
{
  struct stat d;

  if(stat(dir, &d) != 0)
    return false;

  for(strlist_t* p = opt->own_runtime_paths; p != NULL; p = strlist_next(p))
  {
    struct stat o;

    if((stat(strlist_data(p), &o) == 0) && (o.st_dev == d.st_dev) &&
      (o.st_ino == d.st_ino))
      return true;
  }

  return false;
}

// The triple the libponyrt.bc in dir is built for, or NULL when dir has none
// or it isn't readable bitcode.
static const char* bitcode_triple(pass_opt_t* opt, const char* dir)
{
  char path[PATH_MAX];
  snprintf(path, sizeof(path), "%s/libponyrt.bc", dir);

  llvm::ErrorOr<std::unique_ptr<llvm::MemoryBuffer>> buf =
    llvm::MemoryBuffer::getFile(path);

  if(!buf)
    return NULL;

  llvm::Expected<std::string> triple =
    llvm::getBitcodeTargetTriple((*buf)->getMemBufferRef());

  if(!triple)
  {
    llvm::consumeError(triple.takeError());
    return NULL;
  }

  return stringtab(opt->strtab, triple->c_str());
}

typedef enum runtime_dir_kind_t
{
  // Nothing records what the runtime in the directory is built for.
  RUNTIME_DIR_UNKNOWN,
  RUNTIME_DIR_SERVES,
  RUNTIME_DIR_OTHER_TARGET
} runtime_dir_kind_t;

typedef struct runtime_dir_t
{
  runtime_dir_kind_t kind;
  runtime_match_t match;
  const char* triple;
} runtime_dir_t;

// What ponyc knows about the static runtime in a directory: in one of ponyc's
// own directories, the triple the build recorded for ponyc's own runtime;
// elsewhere, or when the build recorded none, the triple of the directory's
// libponyrt.bc. Without either, nothing records the runtime's target.
static runtime_dir_t check_runtime_dir(pass_opt_t* opt, const char* dir,
  bool target_is_musl)
{
  runtime_dir_t r = {RUNTIME_DIR_UNKNOWN, RUNTIME_MATCH, NULL};
  const char* triple = is_own_runtime_dir(opt, dir)
    ? ponyc_own_runtime_triple() : NULL;

  if(triple == NULL)
    triple = bitcode_triple(opt, dir);

  if(triple == NULL)
    return r;

  r.triple = triple;
  r.match = target_runtime_match(triple, opt->triple, opt->cpu, target_is_musl);
  r.kind = (r.match == RUNTIME_MATCH)
    ? RUNTIME_DIR_SERVES : RUNTIME_DIR_OTHER_TARGET;
  return r;
}

// A directory ponyc doesn't take the runtime or crt objects from: the triple
// its runtime is built for, or NULL when it records none, and the reason.
typedef struct refused_dir_t
{
  const char* dir;
  const char* triple;
  const char* reason;
} refused_dir_t;

// The ELF link never has a macOS target, so a mismatch here is another
// architecture or OS.
static const char* other_target_reason(runtime_match_t match)
{
  const char* reason = runtime_match_reason(match);
  return (reason != NULL) ? reason : "another architecture or OS";
}

static void add_refused(std::vector<refused_dir_t>* refused, const char* dir,
  const char* triple, const char* reason)
{
  for(const refused_dir_t& r : *refused)
  {
    if(strcmp(r.dir, dir) == 0)
      return;
  }

  refused->push_back({dir, triple, reason});
}

// The crtbegin object ponyc links for this link mode.
static const char* crt_object_name(pass_opt_t* opt)
{
  return opt->staticbin ? "crtbeginT.o" : "crtbeginS.o";
}

// True if dir holds the link mode's crt object for the target's ELF machine.
static bool has_target_crt(pass_opt_t* opt, const char* dir)
{
  char buf[PATH_MAX];
  snprintf(buf, sizeof(buf), "%s/%s", dir, crt_object_name(opt));
  return file_exists(buf) &&
    elf_matches_target(buf, expected_elf_machine(opt->triple));
}

// True if dir holds the link mode's crt object as an ELF object for another
// ELF machine.
static bool has_other_crt(pass_opt_t* opt, const char* dir)
{
  char buf[PATH_MAX];
  snprintf(buf, sizeof(buf), "%s/%s", dir, crt_object_name(opt));
  int machine = elf_machine(buf);
  int target = expected_elf_machine(opt->triple);
  return (machine >= 0) && (target != 0) && (machine != target);
}

// The first program lib path that may supply crt objects for the target, or
// NULL: one whose runtime serves the target or records no target, or one
// built for another C library only. compiler-rt's crtbegin and crtend
// reference only weak symbols (__cxa_finalize and the frame registration
// functions), so they don't depend on the C library. Each directory refused
// for another ABI, OS or architecture, or a newer ARM architecture version,
// is added to refused.
static const char* find_crt_dir(compile_t* c, bool target_is_musl,
  std::vector<refused_dir_t>* refused)
{
  pass_opt_t* opt = c->opt;

  for(size_t i = 0; i < c->lib_path_count; i++)
  {
    const char* dir = c->lib_paths[i];

    if(!has_target_crt(opt, dir))
      continue;

    runtime_dir_t r = check_runtime_dir(opt, dir, target_is_musl);

    if(r.kind != RUNTIME_DIR_OTHER_TARGET)
      return dir;

    // target_runtime_match returns only the first difference. Compare again
    // as if the target used this directory's C library, so a directory is
    // refused only for a difference other than the C library.
    runtime_match_t match = r.match;

    if(match == RUNTIME_OTHER_LIBC)
    {
      match = target_runtime_match(r.triple, opt->triple, opt->cpu,
        !target_is_musl);

      if(match == RUNTIME_MATCH)
        return dir;
    }

    add_refused(refused, dir, r.triple, other_target_reason(match));
  }

  return NULL;
}

// The BSDs ship one PIC-enabled libponyrt.a.
static bool runtime_archive_is_pic(pass_opt_t* opt, bool bsd)
{
  return !bsd && !opt->staticbin && opt->pic;
}

static const char* runtime_archive_name(pass_opt_t* opt, bool bsd)
{
  return runtime_archive_is_pic(opt, bsd) ? "libponyrt-pic.a" : "libponyrt.a";
}

static const char* runtime_link_name(pass_opt_t* opt, bool bsd)
{
  return runtime_archive_is_pic(opt, bsd) ? "-lponyrt-pic" : "-lponyrt";
}

// The directories on the link's -L list that may hold a Pony runtime, in the
// order link_exe_lld_elf adds them: the --lib-path directories, then
// system_dirs (the sysroot and GCC directories), then the program lib paths.
// The standard fallback and Nix directories after them are left out.
static std::vector<const char*> runtime_link_order(compile_t* c,
  const char* const* system_dirs, size_t system_dir_count)
{
  std::vector<const char*> dirs;

  for(strlist_t* p = c->opt->lib_search_paths; p != NULL; p = strlist_next(p))
    dirs.push_back(strlist_data(p));

  dirs.insert(dirs.end(), system_dirs, system_dirs + system_dir_count);
  dirs.insert(dirs.end(), c->lib_paths,
    c->lib_paths + c->lib_path_count);
  return dirs;
}

// True if the static runtime in dir is known to be built for another target,
// with why set to the refusal: when its triple (see check_runtime_dir) is for
// another target, or, on Linux, when it has no triple and dir holds the link
// mode's crt object for another ELF machine. *checked, if not NULL, is set to
// check_runtime_dir's result.
static bool known_other_target(pass_opt_t* opt, const char* dir, bool bsd,
  bool target_is_musl, refused_dir_t* why, runtime_dir_t* checked)
{
  runtime_dir_t r = check_runtime_dir(opt, dir, target_is_musl);

  if(checked != NULL)
    *checked = r;

  if(r.kind == RUNTIME_DIR_OTHER_TARGET)
  {
    *why = {dir, r.triple, other_target_reason(r.match)};
    return true;
  }

  if((r.kind == RUNTIME_DIR_UNKNOWN) && !bsd && has_other_crt(opt, dir))
  {
    *why = {dir, NULL, "crt objects for another architecture"};
    return true;
  }

  return false;
}

typedef enum runtime_inputs_result_t
{
  RUNTIME_INPUTS_OK,
  RUNTIME_INPUTS_NO_RUNTIME,
  RUNTIME_INPUTS_NO_CRT
} runtime_inputs_result_t;

typedef struct runtime_inputs_t
{
  // The directory the static runtime comes from, or NULL when the runtime is
  // merged or the link finds it by name in no directory ponyc looked in.
  const char* runtime_dir;
  // The runtime's archive when ponyc links it by full path, or NULL.
  const char* archive;
  // NULL on the BSDs.
  const char* crt_dir;
  // Directories passed over for the runtime and for crt objects.
  std::vector<refused_dir_t> refused;
  std::vector<refused_dir_t> crt_refused;
} runtime_inputs_t;

// The first directory in dirs that holds the runtime archive, or NULL.
static const char* first_holder(pass_opt_t* opt, bool bsd,
  const std::vector<const char*>& dirs)
{
  const char* name = runtime_archive_name(opt, bsd);

  for(const char* dir : dirs)
  {
    char archive[PATH_MAX];
    snprintf(archive, sizeof(archive), "%s/%s", dir, name);

    if(file_exists(archive))
      return dir;
  }

  return NULL;
}

// Sets in->runtime_dir and in->archive to the first directory in dirs that
// holds the archive and isn't known to be built for another target, and
// returns true; false if there is none. On Linux the directory also needs crt
// objects for the target's ELF machine, unless its runtime is known to be
// built for the target. Each directory passed over that holds the archive, or
// a libponyrt.bc for another target, is added to in->refused.
static bool find_other_runtime(compile_t* c, bool bsd, bool target_is_musl,
  const std::vector<const char*>& dirs, runtime_inputs_t* in)
{
  pass_opt_t* opt = c->opt;
  const char* name = runtime_archive_name(opt, bsd);

  for(const char* dir : dirs)
  {
    char archive[PATH_MAX];
    char bc[PATH_MAX];
    snprintf(archive, sizeof(archive), "%s/%s", dir, name);
    snprintf(bc, sizeof(bc), "%s/libponyrt.bc", dir);
    bool has_archive = file_exists(archive);
    refused_dir_t why;

    runtime_dir_t r;

    if(known_other_target(opt, dir, bsd, target_is_musl, &why, &r))
    {
      if(has_archive || file_exists(bc))
        add_refused(&in->refused, why.dir, why.triple, why.reason);

      continue;
    }

    if(!has_archive)
      continue;

    if(!bsd && !has_target_crt(opt, dir) && (r.kind != RUNTIME_DIR_SERVES))
    {
      printbuf_t* b = printbuf_new();
      printbuf(b, "no %s for the target's architecture",
        crt_object_name(opt));
      add_refused(&in->refused, dir, NULL, stringtab(opt->strtab, b->m));
      printbuf_free(b);
      continue;
    }

    in->runtime_dir = dir;
    in->archive = stringtab(opt->strtab, archive);
    return true;
  }

  return false;
}

// See select_runtime_link_inputs. merged_dir is the merged bitcode's
// directory, or NULL.
static runtime_inputs_result_t choose_runtime_inputs(compile_t* c,
  const char* merged_dir, const char* const* system_dirs,
  size_t system_dir_count, runtime_inputs_t* in)
{
  pass_opt_t* opt = c->opt;
  bool bsd = target_is_bsd(opt->triple);
  bool target_is_musl = target_libc_is_musl(opt);
  std::vector<const char*> link_order = runtime_link_order(c, system_dirs,
    system_dir_count);

  in->runtime_dir = NULL;
  in->archive = NULL;
  in->crt_dir = NULL;

  if(merged_dir == NULL)
  {
    const char* by_path = NULL;

    for(size_t i = 0; !bsd && (i < c->lib_path_count); i++)
    {
      if(has_target_crt(opt, c->lib_paths[i]))
      {
        by_path = c->lib_paths[i];
        break;
      }
    }

    char archive[PATH_MAX];

    if(by_path != NULL)
    {
      snprintf(archive, sizeof(archive), "%s/%s", by_path,
        runtime_archive_name(opt, bsd));

      if(!file_exists(archive))
        by_path = NULL;
    }

    const char* dir = (by_path != NULL) ? by_path
      : first_holder(opt, bsd, link_order);
    refused_dir_t why;

    if((dir == NULL) ||
      !known_other_target(opt, dir, bsd, target_is_musl, &why, NULL))
    {
      in->runtime_dir = dir;

      if(by_path != NULL)
        in->archive = stringtab(opt->strtab, archive);
    } else {
      add_refused(&in->refused, why.dir, why.triple, why.reason);
      std::vector<const char*> others = bsd ? link_order
        : std::vector<const char*>(c->lib_paths,
          c->lib_paths + c->lib_path_count);

      if(!find_other_runtime(c, bsd, target_is_musl, others, in))
        return RUNTIME_INPUTS_NO_RUNTIME;
    }
  }

  if(bsd)
    return RUNTIME_INPUTS_OK;

  const char* crt_from = merged_dir;

  if((crt_from == NULL) && (in->archive != NULL))
    crt_from = in->runtime_dir;

  if((crt_from != NULL) && has_target_crt(opt, crt_from))
    in->crt_dir = crt_from;
  else
    in->crt_dir = find_crt_dir(c, target_is_musl, &in->crt_refused);

  return (in->crt_dir != NULL) ? RUNTIME_INPUTS_OK : RUNTIME_INPUTS_NO_CRT;
}

static strlist_t* refused_lines(pass_opt_t* opt,
  const std::vector<refused_dir_t>& refused, const char* what);

bool static_runtime_serves_target(compile_t* c, strlist_t** refused)
{
  if(!target_is_linux(c->opt->triple) && !target_is_bsd(c->opt->triple))
    return false;

  runtime_inputs_t in;
  bool serves =
    (choose_runtime_inputs(c, NULL, NULL, 0, &in) == RUNTIME_INPUTS_OK) &&
    (in.runtime_dir != NULL);

  if(!serves && (refused != NULL))
  {
    std::vector<refused_dir_t> crt_only;

    for(const refused_dir_t& r : in.crt_refused)
    {
      bool listed = false;

      for(const refused_dir_t& listed_dir : in.refused)
        listed |= strcmp(listed_dir.dir, r.dir) == 0;

      if(!listed)
        crt_only.push_back(r);
    }

    *refused = refused_lines(c->opt, in.refused, "");
    strlist_t* crt_lines = refused_lines(c->opt, crt_only, "crt objects ");

    for(strlist_t* p = crt_lines; p != NULL; p = strlist_next(p))
      *refused = strlist_append(*refused, strlist_data(p));

    strlist_free(crt_lines);
  }

  return serves;
}

// One line for each refused directory, for an error. what names what was
// refused when it isn't the runtime, such as "crt objects ".
static strlist_t* refused_lines(pass_opt_t* opt,
  const std::vector<refused_dir_t>& refused, const char* what)
{
  strlist_t* lines = NULL;

  for(const refused_dir_t& r : refused)
  {
    printbuf_t* line = printbuf_new();

    if(r.triple != NULL)
      printbuf(line, "%s (%sbuilt for %s: %s)", r.dir, what, r.triple,
        r.reason);
    else
      printbuf(line, "%s (%s%s)", r.dir, what, r.reason);

    lines = strlist_append(lines, stringtab(opt->strtab, line->m));
    printbuf_free(line);
  }

  return lines;
}

static void print_refused(const std::vector<refused_dir_t>& refused,
  const std::vector<refused_dir_t>* printed)
{
  for(const refused_dir_t& r : refused)
  {
    bool seen = false;

    for(size_t i = 0; (printed != NULL) && (i < printed->size()); i++)
      seen |= strcmp((*printed)[i].dir, r.dir) == 0;

    if(seen)
      continue;

    if(r.triple != NULL)
      fprintf(stderr, "Skipping %s: built for %s (%s)\n", r.dir, r.triple,
        r.reason);
    else
      fprintf(stderr, "Skipping %s: %s\n", r.dir, r.reason);
  }
}

bool select_runtime_link_inputs(compile_t* c, const char* const* system_dirs,
  size_t system_dir_count, const char** crt_dir, const char** archive)
{
  runtime_inputs_t in;
  const char* merged_dir =
    c->runtime_bitcode_merged ? c->merged_runtime_dir : NULL;
  runtime_inputs_result_t result = choose_runtime_inputs(c, merged_dir,
    system_dirs, system_dir_count, &in);

  if(c->opt->verbosity >= VERBOSITY_INFO)
  {
    print_refused(in.refused, NULL);
    print_refused(in.crt_refused, &in.refused);

    if((result == RUNTIME_INPUTS_OK) && (in.runtime_dir != NULL))
      fprintf(stderr, "Using the Pony runtime in %s\n", in.runtime_dir);
  }

  printbuf_t* heading = printbuf_new();
  strlist_t* lines = NULL;

  switch(result)
  {
    case RUNTIME_INPUTS_OK:
      break;

    case RUNTIME_INPUTS_NO_RUNTIME:
      printbuf(heading, "could not find a Pony runtime for %s that ponyc can "
        "link. Build a Pony runtime for this target%s, and add its directory "
        "with --path or PONYPATH.", runtime_target_label(c),
        target_is_bsd(c->opt->triple) ? "" : ", with its crt objects");
      lines = refused_lines(c->opt, in.refused, "");
      runtime_dirs_error(c->opt->check.errors, heading->m, lines);
      break;

    case RUNTIME_INPUTS_NO_CRT:
      printbuf(heading, "could not find crt objects (%s) for %s. Put crt "
        "objects built for this target in a directory, and add that directory "
        "with --path or PONYPATH.", crt_object_name(c->opt),
        runtime_target_label(c));
      lines = refused_lines(c->opt, in.crt_refused, "");
      runtime_dirs_error(c->opt->check.errors, heading->m, lines);
      break;
  }

  strlist_free(lines);
  printbuf_free(heading);
  *archive = in.archive;

  if(crt_dir != NULL)
    *crt_dir = in.crt_dir;

  return result == RUNTIME_INPUTS_OK;
}

// DragonFly-specific GCC runtime directory finder. Two layouts coexist:
//
//   nested (pkg gccNN):  <sysroot>/usr/local/lib/gccNN/gcc/<triple>/<ver>/
//   flat   (base gccNN): <sysroot>/usr/lib/gccNN/
//
// Pkg gcc is preferred because libponyrt is built with it (per BUILD.md).
// The flat (base) layout exists but uses libgcc_pic rather than libgcc_s
// and ships no libatomic/libexecinfo of its own, so an embedded LLD link
// against it will fail to resolve symbols — we warn and proceed (rather
// than abort) so the linker emits the actionable diagnostic rather than
// ponyc failing first with a vaguer one.
//
// The generic find_gcc_lib_dir below assumes <base>/<triple>/<ver>/
// nesting under fixed base_patterns (/usr/lib/gcc, /usr/lib/gcc-cross,
// /usr/local/lib/gcc, ...). Neither DragonFly layout matches: pkg gcc
// installs to /usr/local/lib/gccNN (NN suffix, not the bare /gcc dir),
// and base gcc has no <triple>/<ver>/ nesting. Hence a separate helper.
//
// Return contract: when pass 1 finds a result, the returned path is the
// deepest layer (gccNN/gcc/<triple>/<ver>/) — the gcc-root (where
// libgcc_s.so and libatomic.so live) is exactly 3 levels above it. The
// caller depends on this for -L<gcc_root> and -rpath=<gcc_root>; if the
// return contract changes the call site in link_exe_lld_elf must change
// in lockstep.
static const char* find_dragonfly_gcc_lib_dir(const char* sysroot,
  const char* arch_prefix, strtable_t* strtab)
{
  char buf[PATH_MAX];

  // Pass 1: nested pkg layout. Walk /usr/local/lib/gccNN/gcc/<triple>/<ver>/.
  // Filter <triple> by arch_prefix so a host with both x86_64 and aarch64
  // gcc installs (cross toolchains) picks the right one, mirroring
  // find_gcc_lib_dir below. Today ponyc-on-DragonFly is x86_64-only but
  // the filter is cheap defense in depth.
  int best_gcc_major = -1;
  int best_ver = -1;
  const char* best_dir = NULL;
  size_t prefix_len = strlen(arch_prefix);

  snprintf(buf, sizeof(buf), "%s/usr/local/lib", sysroot);
  DIR* base_dir = opendir(buf);
  if(base_dir != NULL)
  {
    struct dirent* entry;
    while((entry = readdir(base_dir)) != NULL)
    {
      if(strncmp(entry->d_name, "gcc", 3) != 0)
        continue;
      int gcc_major = atoi(entry->d_name + 3);
      if(gcc_major <= 0)
        continue;

      char gcc_subdir[PATH_MAX];
      int n = snprintf(gcc_subdir, sizeof(gcc_subdir),
        "%s/usr/local/lib/%s/gcc", sysroot, entry->d_name);
      if(n < 0 || (size_t)n >= sizeof(gcc_subdir))
        continue;
      DIR* gcc_sub = opendir(gcc_subdir);
      if(gcc_sub == NULL)
        continue;

      struct dirent* triple_entry;
      while((triple_entry = readdir(gcc_sub)) != NULL)
      {
        if(triple_entry->d_name[0] == '.')
          continue;
        if(!arch_prefix_matches(triple_entry->d_name, arch_prefix, prefix_len))
          continue;

        char triple_dir[PATH_MAX];
        n = snprintf(triple_dir, sizeof(triple_dir), "%s/%s",
          gcc_subdir, triple_entry->d_name);
        if(n < 0 || (size_t)n >= sizeof(triple_dir))
          continue;
        DIR* ver_dir = opendir(triple_dir);
        if(ver_dir == NULL)
          continue;

        struct dirent* ver_entry;
        while((ver_entry = readdir(ver_dir)) != NULL)
        {
          if(ver_entry->d_name[0] == '.')
            continue;
          int ver = atoi(ver_entry->d_name);
          if(ver <= 0)
            continue;

          char libgcc[PATH_MAX];
          n = snprintf(libgcc, sizeof(libgcc), "%s/%s/libgcc.a",
            triple_dir, ver_entry->d_name);
          if(n < 0 || (size_t)n >= sizeof(libgcc))
            continue;
          if(!file_exists(libgcc))
            continue;

          if(gcc_major > best_gcc_major
            || (gcc_major == best_gcc_major && ver > best_ver))
          {
            best_gcc_major = gcc_major;
            best_ver = ver;
            char result[PATH_MAX];
            n = snprintf(result, sizeof(result), "%s/%s",
              triple_dir, ver_entry->d_name);
            if(n < 0 || (size_t)n >= sizeof(result))
              continue;
            best_dir = stringtab(strtab, result);
          }
        }
        closedir(ver_dir);
      }
      closedir(gcc_sub);
    }
    closedir(base_dir);
  }

  if(best_dir != NULL)
    return best_dir;

  // Pass 2: flat base layout. Walk /usr/lib/gccNN/. Base gcc lacks
  // libgcc_s, libatomic, and libexecinfo's static-link companion, so the
  // link will fail downstream — but the linker's "cannot find -lX" output
  // is the actionable diagnostic for the user. Warn loudly here so the
  // root cause is visible before the linker error.
  best_gcc_major = -1;

  snprintf(buf, sizeof(buf), "%s/usr/lib", sysroot);
  base_dir = opendir(buf);
  if(base_dir != NULL)
  {
    struct dirent* entry;
    while((entry = readdir(base_dir)) != NULL)
    {
      if(strncmp(entry->d_name, "gcc", 3) != 0)
        continue;
      int gcc_major = atoi(entry->d_name + 3);
      if(gcc_major <= 0)
        continue;

      char libgcc[PATH_MAX];
      int n = snprintf(libgcc, sizeof(libgcc), "%s/usr/lib/%s/libgcc.a",
        sysroot, entry->d_name);
      if(n < 0 || (size_t)n >= sizeof(libgcc))
        continue;
      if(!file_exists(libgcc))
        continue;

      if(gcc_major > best_gcc_major)
      {
        best_gcc_major = gcc_major;
        char result[PATH_MAX];
        n = snprintf(result, sizeof(result), "%s/usr/lib/%s",
          sysroot, entry->d_name);
        if(n < 0 || (size_t)n >= sizeof(result))
          continue;
        best_dir = stringtab(strtab, result);
      }
    }
    closedir(base_dir);
  }

  if(best_dir != NULL)
  {
    fprintf(stderr,
      "Warning: DragonFly pkg gcc not found; falling back to base GCC at"
      " %s.\n  The link will likely fail to resolve -lgcc_s/-latomic — base"
      " gcc lacks them.\n  Install pkg gcc (e.g. gcc13) to fix.\n",
      best_dir);
  }

  return best_dir;
}

const char* find_gcc_lib_dir(const char* sysroot,
  const char* arch_prefix, pass_opt_t* opt)
{
  // Search for GCC runtime library directory containing libgcc.a.
  // Check multiple base paths and pick the highest version.
  //
  // GCC installs its runtime libraries under <base>/<triple>/<version>/.
  // The triple directory name varies across distros — it may be the
  // stripped triple (x86_64-linux-gnu on Ubuntu), the vendor triple
  // (x86_64-alpine-linux-musl on Alpine), or something else entirely
  // (x86_64-pc-linux-gnu on Arch). Rather than guessing which vendor
  // string GCC uses, enumerate all subdirectories under each base path
  // and check each for versioned libgcc.a. Filter by arch_prefix and OS to
  // skip GCCs that build for another platform, and prefer a GCC for the
  // target's C library and ABI.
  //
  // Debian/Ubuntu cross-compiler packages install to /usr/lib/gcc-cross/
  // rather than /usr/lib/gcc/. Custom GCC cross-compiler builds (e.g. the
  // arm/armhf CI containers) install to /usr/local/lib/gcc/.
  const char* base_patterns[11];
  int pattern_count = 0;

  char sysroot_rel[PATH_MAX];
  char sysroot_rel_cross[PATH_MAX];
  char sysroot_parent_rel[PATH_MAX];
  char sysroot_parent_rel_cross[PATH_MAX];
  char sysroot_usr_lib[PATH_MAX];
  char sysroot_usr_lib64[PATH_MAX];

  base_patterns[pattern_count++] = "/usr/lib64/gcc";
  base_patterns[pattern_count++] = "/usr/lib/gcc";
  base_patterns[pattern_count++] = "/usr/lib/gcc-cross";
  base_patterns[pattern_count++] = "/usr/local/lib/gcc";
  base_patterns[pattern_count++] = "/usr/local/lib/gcc-cross";

  // <sysroot>/../lib/gcc (handles sysroot=/usr/<triple>)
  snprintf(sysroot_rel, sizeof(sysroot_rel), "%s/../lib/gcc", sysroot);
  base_patterns[pattern_count++] = sysroot_rel;

  snprintf(sysroot_rel_cross, sizeof(sysroot_rel_cross),
    "%s/../lib/gcc-cross", sysroot);
  base_patterns[pattern_count++] = sysroot_rel_cross;

  // <sysroot>/../../lib/gcc (handles sysroot=/usr/local/<triple>/libc)
  snprintf(sysroot_parent_rel, sizeof(sysroot_parent_rel),
    "%s/../../lib/gcc", sysroot);
  base_patterns[pattern_count++] = sysroot_parent_rel;

  snprintf(sysroot_parent_rel_cross, sizeof(sysroot_parent_rel_cross),
    "%s/../../lib/gcc-cross", sysroot);
  base_patterns[pattern_count++] = sysroot_parent_rel_cross;

  // <sysroot>/usr/lib/gcc (a GCC installed in the target's root filesystem,
  // such as an Alpine root used as a sysroot)
  snprintf(sysroot_usr_lib, sizeof(sysroot_usr_lib), "%s/usr/lib/gcc",
    sysroot);
  base_patterns[pattern_count++] = sysroot_usr_lib;

  snprintf(sysroot_usr_lib64, sizeof(sysroot_usr_lib64), "%s/usr/lib64/gcc",
    sysroot);
  base_patterns[pattern_count++] = sysroot_usr_lib64;

  // The newest GCC for the target's C library and ABI, and the newest for
  // another C library or ABI. The second is used only when no GCC or Nix
  // toolchain matches, as a sysroot without a GCC of its own still needs
  // libgcc.a from somewhere.
  const char* best_dir = NULL;
  int best_version = -1;
  const char* other_abi_dir = NULL;
  int other_abi_version = -1;
  llvm::Triple target(opt->triple);
  bool target_is_musl = target_libc_is_musl(opt);

  for(int p = 0; p < pattern_count; p++)
  {
    // Enumerate triple directories under this base path.
    DIR* base_dir = opendir(base_patterns[p]);
    if(base_dir == NULL)
      continue;

    size_t prefix_len = strlen(arch_prefix);

    struct dirent* triple_entry;
    while((triple_entry = readdir(base_dir)) != NULL)
    {
      if(triple_entry->d_name[0] == '.')
        continue;

      // Skip cross-compiler directories for a different architecture.
      if(!arch_prefix_matches(triple_entry->d_name, arch_prefix, prefix_len))
        continue;

      // Skip a GCC that builds for another OS or for no OS, such as the
      // build machine's Linux GCC when the target is FreeBSD, a mingw-w64
      // GCC, or a bare-metal arm-none-eabi GCC. A hosted GCC names its OS.
      llvm::Triple dir_triple(llvm::Triple::normalize(triple_entry->d_name));
      if(dir_triple.getOS() != target.getOS())
        continue;

      // Rank a GCC for another C library, ARM float ABI or x32 ABI, such as
      // the build machine's glibc GCC when the target is musl, below every
      // GCC for the target's. A Linux GCC whose name has no environment, such
      // as x86_64-redhat-linux, is glibc.
      bool abi_matches = target_abi_matches(triple_entry->d_name,
        opt->triple, target_is_musl);
      const char** dir = abi_matches ? &best_dir : &other_abi_dir;
      int* dir_version = abi_matches ? &best_version : &other_abi_version;

      char triple_dir[PATH_MAX];
      snprintf(triple_dir, sizeof(triple_dir), "%s/%s",
        base_patterns[p], triple_entry->d_name);

      // Search version directories within this triple directory.
      DIR* ver_dir = opendir(triple_dir);
      if(ver_dir == NULL)
        continue;

      struct dirent* ver_entry;
      while((ver_entry = readdir(ver_dir)) != NULL)
      {
        if(ver_entry->d_name[0] == '.')
          continue;

        // Parse leading numeric component for version comparison.
        int version = atoi(ver_entry->d_name);
        if(version <= 0)
          continue;

        char candidate[PATH_MAX];
        if(!pony_snprintf_fits(snprintf(candidate, sizeof(candidate),
          "%s/%s/libgcc.a", triple_dir, ver_entry->d_name),
          sizeof(candidate)))
          continue;

        if(file_exists(candidate) && version > *dir_version)
        {
          char result[PATH_MAX];
          if(!pony_snprintf_fits(snprintf(result, sizeof(result), "%s/%s",
            triple_dir, ver_entry->d_name), sizeof(result)))
            continue;

          *dir_version = version;
          *dir = stringtab(opt->strtab, result);
        }
      }

      closedir(ver_dir);
    }

    closedir(base_dir);
  }

  // Nix fallback: a Nix closure contains exactly one GCC, so
  // version-picking is unnecessary — a flat search for libgcc.a suffices.
  if(best_dir == NULL)
  {
    nixenv_t nix;
    if(nixenv_probe_target(opt, &nix))
    {
      char candidate[PATH_MAX];
      for(size_t i = 0; i < nix.lib_dir_count; i++)
      {
        snprintf(candidate, sizeof(candidate), "%s/libgcc.a",
          nix.lib_dirs[i]);
        if(file_exists(candidate))
          return nix.lib_dirs[i];
      }
    }
  }

  return (best_dir != NULL) ? best_dir : other_abi_dir;
}

// The cross-toolchain sysroot to use when cross-compiling without an
// explicit --sysroot: the four standard /usr/<triple> locations, each
// validated by an arch-matching libc crt object. SHARED between the ELF
// linker (resolve_sysroot, below) and the C shim compiler (gencshim's
// c_shim_sysroot) so a cross build resolves the SAME sysroot whether it is
// linking or compiling a shim — one definition, so the two can't drift.
// Returns the sysroot path, or NULL after emitting the "requires --sysroot"
// error when none of the candidates holds a matching libc.
const char* find_cross_toolchain_sysroot(pass_opt_t* opt, errors_t* errors)
{
  // The toolchain directory is named by the GNU triple; a multiarch libc
  // directory inside it by the multiarch tuple.
  const char* sys_triple = system_triple(opt);
  const char* toolchain_triple = cross_toolchain_triple(opt);
  uint16_t target_machine = expected_elf_machine(opt->triple);

  const char* candidates[4];
  char buf[PATH_MAX];

  snprintf(buf, sizeof(buf), "/usr/%s", toolchain_triple);
  candidates[0] = stringtab(opt->strtab, buf);

  snprintf(buf, sizeof(buf), "/usr/local/%s", toolchain_triple);
  candidates[1] = stringtab(opt->strtab, buf);

  snprintf(buf, sizeof(buf), "/usr/%s/libc", toolchain_triple);
  candidates[2] = stringtab(opt->strtab, buf);

  snprintf(buf, sizeof(buf), "/usr/local/%s/libc", toolchain_triple);
  candidates[3] = stringtab(opt->strtab, buf);

  for(int i = 0; i < 4; i++)
  {
    if(find_libc_crt_dir(candidates[i], sys_triple, target_machine, opt)
      != NULL)
      return candidates[i];
  }

  std::string nix_note;
  nixenv_t nix;
  nixenv_t target_nix;
  if(nixenv_probe(&nix, opt->strtab) && !nixenv_probe_target(opt, &target_nix))
  {
    const char* target_loader = triple_dynamic_linker(opt);
    nix_note = std::string("\n  ponyc doesn't use the Nix environment (NIX_CC)"
      " for this build: the Nix toolchain's dynamic linker is ")
      + ((nix.dynamic_linker != NULL) ? nix.dynamic_linker : "not recorded")
      + ((target_loader != NULL)
        ? std::string(", and the target's is ") + target_loader + "."
        : std::string(", and ponyc knows no dynamic linker for this"
          " target."));
  }

  errorf(errors, NULL,
    "cross-compiling for %s requires --sysroot=<path>\n"
    "  Searched: %s/, %s/,\n"
    "           %s/, %s/\n"
    "  Install a cross-toolchain or specify --sysroot explicitly.%s",
    opt->triple,
    candidates[0], candidates[1], candidates[2], candidates[3],
    nix_note.c_str());

  return NULL;
}

static const char* resolve_sysroot(compile_t* c, const char* sys_triple,
  errors_t* errors)
{
  uint16_t target_machine = expected_elf_machine(c->opt->triple);

  // If user specified --sysroot, validate it.
  if(c->opt->sysroot != NULL && c->opt->sysroot[0] != '\0')
  {
    if(find_libc_crt_dir(c->opt->sysroot, sys_triple, target_machine, c->opt)
      != NULL)
      return c->opt->sysroot;

    errorf(errors, NULL,
      "sysroot '%s' does not contain a libc crt startup object "
      "(crt1.o or crt0.o) matching target architecture '%s'\n"
      "  Searched: %s/usr/lib/%s/, %s/usr/lib/, %s/lib/%s/, %s/lib/,\n"
      "            %s/usr/lib64/, %s/lib64/",
      c->opt->sysroot,
      c->opt->triple,
      c->opt->sysroot, sys_triple,
      c->opt->sysroot,
      c->opt->sysroot, sys_triple,
      c->opt->sysroot,
      c->opt->sysroot,
      c->opt->sysroot);
    return NULL;
  }

  // Native compilation: use host root filesystem.
  if(!is_cross_compiling(c->opt))
    return "";

  // Cross build with no --sysroot: auto-detect from the standard
  // cross-toolchain locations. The shim compiler shares this function.
  return find_cross_toolchain_sysroot(c->opt, errors);
}

// Write text to a new file at path. Returns 0, an errno value when the open or
// the close failed, or -1 when only a write failed.
static int write_text(const std::string& path, const char* text)
{
  FILE* f = ponyint_create_file(path.c_str(), 0600, PONY_CREATE_TEXT);
  if(f == NULL)
    return (errno != 0) ? errno : -1;

  fputs(text, f);

  bool write_failed = (ferror(f) != 0);

  if(fclose(f) != 0)
    return (errno != 0) ? errno : -1;

  return write_failed ? -1 : 0;
}

// Write one entry per line to a new file at path. Returns what write_text
// returns.
static int write_lines(const std::string& path,
  const std::vector<std::string>& lines)
{
  std::string text;

  for(const std::string& line : lines)
  {
    text += line;
    text += '\n';
  }

  return write_text(path, text.c_str());
}

// Run ponylink for the link and wait for it or, when opt->defer_link is set,
// store the job in opt->pending_link for the caller to run. lto_objects is
// the directory lld writes LTO objects to (macOS with debug info kept), or
// NULL; with dsym, the executable's dSYM bundle is rebuilt (macOS).
static bool run_link(compile_t* c, const char* file_exe,
  std::vector<const char*>& args, const link_inputs_t* inputs,
  const char* lto_objects, bool dsym)
{
  errors_t* errors = c->opt->check.errors;

  char exe_dir[PATH_MAX];
  if(!get_compiler_exe_directory(exe_dir, c->opt->argv0))
  {
    errorf(errors, NULL, "unable to locate ponyc directory for ponylink");
    return false;
  }

  link_job_t* job = new link_job_t();
  job->ponylink = std::string(exe_dir) + "ponylink";
  bool verbose = c->opt->verbosity >= VERBOSITY_TOOL_INFO;

  if(access(job->ponylink.c_str(), X_OK) != 0)
  {
    errorf(errors, NULL, "ponylink not found at %s", job->ponylink.c_str());
    delete job;
    return false;
  }

  std::vector<std::string> arg_lines(args.begin(), args.end());
  for(const std::string& arg : arg_lines)
  {
    if(has_line_break(arg.c_str()))
    {
      errorf(errors, NULL,
        "can't link: a linker argument contains a line break: %s",
        arg.c_str());
      delete job;
      return false;
    }
  }

  std::string args_path = std::string(file_exe) + ".lldargs";

  int err = write_lines(args_path, arg_lines);

  if(err != 0)
  {
    if(err > 0)
      errorf(errors, NULL, "failed to write linker args file: %s: %s",
        args_path.c_str(), strerror(err));
    else
      errorf(errors, NULL, "failed to write linker args file: %s",
        args_path.c_str());

    unlink(args_path.c_str());
    delete job;
    return false;
  }

  job->options.args_file = args_path;
  job->options.verbose = verbose;

  for(size_t i = 0; i < inputs->bc_count; i++)
    job->options.remove.push_back(inputs->bc_files[i]);

  job->options.remove.push_back(args_path);

  if(inputs->linker_script != NULL)
    job->options.remove.push_back(inputs->linker_script);

  if(lto_objects != NULL)
    job->options.remove_tree.push_back(lto_objects);

  if(inputs->mutate_tmp != NULL)
  {
    job->options.mutate_tmp = inputs->mutate_tmp;
    job->options.mutate_final = inputs->mutate_final;
  }

  size_t c_object_count = program_c_object_count(inputs->program);
  for(size_t i = 0; i < c_object_count; i++)
    job->options.remove_on_success.push_back(
      program_c_object_at(inputs->program, i));

  if(dsym)
    job->options.dsym = file_exe;

  if(c->opt->defer_link)
  {
    if(c->opt->pending_link != NULL)
    {
      errorf(errors, NULL,
        "internal error: a deferred link is already pending");
      ponyc_abandon_link(job);
      return false;
    }

    if(verbose)
      fprintf(stderr, "Handing the link of %s to ponyc\n", file_exe);

    c->opt->pending_link = job;
    return true;
  }

  if(verbose)
    fprintf(stderr, "Linking %s in the compiler\n", file_exe);

  std::vector<const char*> spawn_argv =
    pony_link_job_argv(job->ponylink, job->options);
  pony_command_result_t result = pony_run_command(spawn_argv.data());

  if(result.succeeded())
  {
    delete job;
    return true;
  }

  bool link_exited = (result.kind == pony_command_result_t::EXITED);

  if(link_exited && (result.value == PONYLINK_EXIT_MUTATE_INFO))
  {
    // The executable is linked and ponylink has finished its cleanup; it has
    // already printed why the mutation info is missing.
    errorf(errors, NULL, "linked %s without its mutation info", file_exe);
    delete job;
    return false;
  }

  if(link_exited && ponylink_printed_why(result.value))
  {
    // This error still has to be recorded: a build that fails with no
    // recorded error reports an internal failure.
    errorf(errors, NULL, "linking %s failed", file_exe);
  } else if(link_exited && (result.value == PONYLINK_EXIT_USAGE)) {
    // ponylink printed which option it rejected and removed nothing; the
    // compiler removes the link's files below.
    errorf(errors, NULL, "internal error: ponylink rejected its options");
  } else {
    errorf(errors, NULL, "%s",
      pony_describe_link_status(result, job->ponylink.c_str()).c_str());
  }

  pony_link_remove_temporaries(job->options);
  delete job;
  return false;
}

static bool link_exe_lld_elf(compile_t* c, const link_inputs_t* inputs)
{
  ast_t* program = inputs->program;
  const char** bc_files = inputs->bc_files;
  size_t bc_count = inputs->bc_count;
  errors_t* errors = c->opt->check.errors;

  const char* file_exe =
    suffix_filename(c, c->opt->output, "", c->filename, "");

  if(c->opt->verbosity >= VERBOSITY_MINIMAL)
    fprintf(stderr, "Linking %s\n", file_exe);

  const char* sys_triple = system_triple(c->opt);
  bool is_freebsd = target_is_freebsd(c->opt->triple);
  bool is_dragonfly = target_is_dragonfly(c->opt->triple);
  bool is_openbsd = target_is_openbsd(c->opt->triple);
  // FreeBSD and DragonFly executables are non-PIE by default (matching
  // the base toolchain), and non-PIE is required to link the non-PIC
  // static libraries some programs pull in (e.g. the system libc++ bundled
  // into libponyc-standalone, which the Pony-based tools link). PIE stays
  // the default for dynamic links everywhere else, including OpenBSD which
  // enforces PIE strictly (the kernel refuses to exec non-PIE binaries).
  // This `pie` flag only gates the dynamic-side `-pie` push at the static/
  // dynamic split below; for OpenBSD static, where the binary is still
  // static-PIE, an explicit `-pie` is passed alongside `-static` in the
  // static branch (see comment there for why both flags are needed
  // together).
  bool pie = !c->opt->staticbin && !is_freebsd && !is_dragonfly;

  // Resolve sysroot.
  const char* sysroot = resolve_sysroot(c, sys_triple, errors);
  if(sysroot == NULL)
    return false;

  // Get target-derived values.
  const char* emulation = elf_emulation(c);
  if(emulation == NULL)
  {
    errorf(errors, NULL,
      "unsupported architecture for embedded LLD: %s", c->opt->triple);
    return false;
  }

  const char* dynlinker = dynamic_linker_path(c->opt);
  if(!c->opt->staticbin && dynlinker == NULL)
  {
    errorf(errors, NULL,
      "unsupported architecture for dynamic linking: %s", c->opt->triple);
    return false;
  }

  // Find CRT directories.
  uint16_t target_machine = expected_elf_machine(c->opt->triple);
  const char* libc_crt_dir = find_libc_crt_dir(sysroot, sys_triple,
    target_machine, c->opt);
  if(libc_crt_dir == NULL)
  {
    errorf(errors, NULL,
      "could not find a libc crt startup object (crt1.o or crt0.o) "
      "matching target architecture '%s' in sysroot '%s'",
      c->opt->triple, sysroot);

    struct stat nixos_st;
    if(stat("/etc/NIXOS", &nixos_st) == 0)
    {
      if(getenv("NIX_CC") == NULL)
        errorf(errors, NULL,
          "On NixOS, run ponyc inside nix-shell or nix develop"
          " so that NIX_CC, NIX_LDFLAGS, and NIX_CFLAGS_COMPILE are set.");
      else
        errorf(errors, NULL,
          "NIX_CC is set but NIX_LDFLAGS appears missing or empty."
          " Check your Nix shell derivation.");
    }

    return false;
  }

  // crtbegin/crtend come from ponyc's shipped compiler-rt CRT on most
  // platforms (on Linux they'd otherwise come from GCC, which the embedded
  // linker must not require). On FreeBSD they're part of the base system in
  // /usr/lib alongside crt1.o, so source them from libc_crt_dir and don't
  // ship our own. On DragonFly they're under a pkg-installed gccNN
  // directory (/usr/local/lib/gccNN/gcc/<triple>/<ver>/) or, as a fallback,
  // under base /usr/lib/gccNN/; the DragonFly-specific resolver finds
  // either layout. On OpenBSD they live in /usr/lib alongside crt0.o
  // (base toolchain is clang + compiler-rt), so the FreeBSD shape applies
  // — source from libc_crt_dir.
  llvm::Triple target_triple(c->opt->triple);
  const char* toolchain_triple = cross_toolchain_triple(c->opt);
  std::string arch_prefix(toolchain_triple);
  arch_prefix.resize(arch_prefix.find('-') + 1);

  const char* runtime_crt_dir = NULL;
  const char* compiler_crt_dir;
  const char* runtime_archive = NULL;
  if(is_freebsd || is_openbsd)
  {
    compiler_crt_dir = libc_crt_dir;
  }
  else if(is_dragonfly)
  {
    compiler_crt_dir = find_dragonfly_gcc_lib_dir(sysroot,
      arch_prefix.c_str(), c->opt->strtab);
    if(compiler_crt_dir == NULL)
    {
      errorf(errors, NULL,
        "could not find GCC runtime directory on DragonFly (searched"
        " %s/usr/local/lib/gcc*/gcc/<triple>/<ver>/ and"
        " %s/usr/lib/gcc*/); install pkg gcc (e.g. gcc13)",
        sysroot, sysroot);
      return false;
    }
  }
  else
  {
    compiler_crt_dir = NULL;
  }

  // GCC lib dir is optional. On DragonFly the GCC dir is the same as
  // compiler_crt_dir (found above by find_dragonfly_gcc_lib_dir); the
  // generic find_gcc_lib_dir's patterns don't match either DragonFly
  // layout.
  const char* gcc_lib_dir;
  if(is_dragonfly)
  {
    gcc_lib_dir = compiler_crt_dir;
  }
  else
  {
    gcc_lib_dir = find_gcc_lib_dir(sysroot, arch_prefix.c_str(), c->opt);
  }

  // The system library directories, in -L order between the --lib-path
  // directories and the program lib paths, and the one that gets an -rpath.
  std::vector<const char*> system_dirs;
  const char* system_rpath = NULL;
  system_dirs.push_back(libc_crt_dir);

  if(gcc_lib_dir != NULL)
  {
    system_dirs.push_back(gcc_lib_dir);

    if(is_dragonfly)
    {
      // Pkg gcc layout: libgcc.a and crtbegin/end live at
      // /usr/local/lib/gccNN/gcc/<triple>/<ver>/, but the shared runtime
      // (libgcc_s.so, libatomic) lives 3 dirs up at /usr/local/lib/gccNN/.
      // Add the root as a -L and as -rpath so libgcc_s.so resolves at
      // runtime (gcc13 doesn't auto-rpath the way base cc does). The flat
      // base layout has no shared libgcc_s anyway — skip both.
      //
      // realpath() the derivation before stamping it into DT_RUNPATH so
      // the binary doesn't carry literal "../../.." segments (visible
      // under readelf -d, and brittle if the binary later moves between
      // sysroots).
      char gcc_root_buf[PATH_MAX];
      snprintf(gcc_root_buf, sizeof(gcc_root_buf), "%s/../../..",
        gcc_lib_dir);
      char gcc_root_canonical[PATH_MAX];
      const char* gcc_root_dir = realpath(gcc_root_buf, gcc_root_canonical)
        != NULL ? gcc_root_canonical : gcc_root_buf;
      char check[PATH_MAX];
      if(pony_snprintf_fits(snprintf(check, sizeof(check), "%s/libgcc_s.so",
        gcc_root_dir), sizeof(check)) && file_exists(check))
      {
        system_rpath = stringtab(c->opt->strtab, gcc_root_dir);
        system_dirs.push_back(system_rpath);
      }
    }
    else
    {
      // GCC installs shared runtime libraries (libatomic, libgcc_s) in
      // <prefix>/<triple>/lib/ while static libraries (libgcc.a) go in
      // <prefix>/lib/gcc[-cross]/<triple>/<version>/. Derive the former
      // from the latter.
      char gcc_target_lib[PATH_MAX];
      snprintf(gcc_target_lib, sizeof(gcc_target_lib),
        "%s/../../../../%s/lib", gcc_lib_dir, toolchain_triple);

      struct stat gcc_target_stat;
      if(stat(gcc_target_lib, &gcc_target_stat) == 0
        && S_ISDIR(gcc_target_stat.st_mode))
        system_dirs.push_back(stringtab(c->opt->strtab, gcc_target_lib));
    }
  }

  bool bsd = is_freebsd || is_openbsd || is_dragonfly;

  if(!select_runtime_link_inputs(c, system_dirs.data(), system_dirs.size(),
    bsd ? NULL : &runtime_crt_dir, &runtime_archive))
    return false;

  if(!bsd)
    compiler_crt_dir = runtime_crt_dir;

  // Build argument vector.
  std::vector<const char*> args;
  char buf[PATH_MAX];

  args.push_back("ld.lld");
  args.push_back("-m");
  args.push_back(emulation);
  args.push_back("-z");
  args.push_back("relro");

  if(c->opt->staticbin)
  {
    args.push_back("-z");
    args.push_back("now");
  }

  args.push_back("--hash-style=both");
  args.push_back("--build-id");
  args.push_back("--eh-frame-hdr");

#if defined(PONY_SANITIZER)
  // FreeBSD: the self-hosted tools link libponyc-standalone.a, which bundles
  // the base system libc++.a — and FreeBSD's libc++.a carries libcxxrt (the
  // C++ ABI) as members (cxxrt_exception.o etc.). The sanitizer fragment
  // spliced below whole-archives libclang_rt.asan, which provides its own
  // __cxa_throw / __cxa_rethrow_primary_exception interceptors; those collide
  // with libcxxrt's, which gets pulled in to satisfy the other C++ ABI symbols
  // (__cxa_begin_catch etc.) the bundled LLVM/lld code references. Allow the
  // duplicate so the asan interceptor (emitted first) wins. Which copy wins is
  // immaterial in practice: the vendored LLVM/lld are built with exceptions
  // disabled (LLVM_ENABLE_EH OFF), so nothing actually throws through
  // __cxa_throw here — the collision is a pure ABI-completeness artifact, not a
  // live unwinding path. Programs that don't bundle a C++ ABI statically — the
  // common case, including any normal Pony program linking only libponyrt —
  // have no duplicate and are unaffected.
  if(is_freebsd)
    args.push_back("--allow-multiple-definition");
#endif

  // OpenBSD's libc CRT defines the program entry point as `__start`
  // (double underscore). lld defaults to `_start` (single underscore) on
  // ELF, so without an explicit override the link fails with an
  // undefined-symbol error for `_start`. Set the entry point on OpenBSD
  // to match what crt0.o/rcrt0.o actually export. Confirmed by the base
  // `cc -v` link recipe on OpenBSD 7.8.
  if(is_openbsd)
  {
    args.push_back("-e");
    args.push_back("__start");
  }

  // Sysroot lets LLD resolve absolute paths in linker scripts (e.g.
  // libc.so referencing /lib/libpthread.so.0) by prepending the sysroot.
  // Our patched LLD falls back to the original path when the
  // sysroot-prefixed path doesn't exist, matching GNU ld behavior.
  snprintf(buf, sizeof(buf), "--sysroot=%s", sysroot);
  args.push_back(stringtab(c->opt->strtab, buf));

  if(c->opt->staticbin)
  {
    args.push_back("-static");
    args.push_back("--as-needed");
    // OpenBSD's static linkage is static-PIE: the startup is rcrt0.o and
    // the binary has a PT_DYNAMIC section for self-relocation. lld with
    // bare -static suppresses PT_DYNAMIC, which leaves the weak _DYNAMIC
    // reference in libpthread.a's rthread_fork.o unresolved (a hard
    // link-time error). Adding -pie alongside -static tells lld "produce
    // static-PIE", which keeps PT_DYNAMIC and lets lld synthesize the
    // _DYNAMIC symbol pointing at it (Writer.cpp:1828-1832).
    if(is_openbsd)
      args.push_back("-pie");
  }
  else
  {
    if(pie)
      args.push_back("-pie");
    args.push_back("-dynamic-linker");
    args.push_back(dynlinker);
  }

  if(c->runtime_bitcode_merged)
  {
    // When runtime bitcode is merged into the program, LTO may internalize
    // PONY_API functions that nothing in the program itself calls. Shared
    // libraries loaded at runtime (e.g. test fixtures, FFI plugins) need
    // these symbols to be visible. Tell the ELF linker to keep them.
    args.push_back("--export-dynamic");
  }

  if(c->opt->strip_debug)
    args.push_back("--strip-debug");

  // CRT startup objects.
  if(is_openbsd)
  {
    // OpenBSD startup-file naming is unique among the supported targets:
    // dynamic PIE uses crt0.o and static uses rcrt0.o (static-PIE
    // startup; the static binary's DYN type comes from rcrt0.o, not from
    // passing -pie alongside -static). Neither matches Linux/FreeBSD/
    // DragonFly's Scrt1.o/crt1.o naming.
    const char* startup = c->opt->staticbin ? "rcrt0.o" : "crt0.o";
    snprintf(buf, sizeof(buf), "%s/%s", libc_crt_dir, startup);
    args.push_back(stringtab(c->opt->strtab, buf));
  }
  else if(pie)
  {
    // PIE startup: prefer Scrt1.o, fall back to crt1.o.
    snprintf(buf, sizeof(buf), "%s/Scrt1.o", libc_crt_dir);
    if(file_exists(buf))
      args.push_back(stringtab(c->opt->strtab, buf));
    else
    {
      snprintf(buf, sizeof(buf), "%s/crt1.o", libc_crt_dir);
      args.push_back(stringtab(c->opt->strtab, buf));
    }
  }
  else
  {
    // Static or non-PIE dynamic (FreeBSD/DragonFly): plain crt1.o startup.
    snprintf(buf, sizeof(buf), "%s/crt1.o", libc_crt_dir);
    args.push_back(stringtab(c->opt->strtab, buf));
  }

  // OpenBSD doesn't ship crti.o/crtn.o — its CRT model uses crt0.o (or
  // rcrt0.o) + crtbegin.o + crtend.o only. Skip the init wrapper here and
  // the matching finalization wrapper at the end of the link line.
  if(!is_openbsd)
  {
    snprintf(buf, sizeof(buf), "%s/crti.o", libc_crt_dir);
    args.push_back(stringtab(c->opt->strtab, buf));
  }

  if(is_openbsd)
  {
    // OpenBSD uses plain crtbegin.o for both static (rcrt0.o-based
    // static-PIE) and dynamic PIE — the S variant (crtbeginS.o) exists in
    // /usr/lib but base cc -v never selects it; the static-PIE path picks
    // up the same crtbegin.o as the dynamic-PIE path.
    snprintf(buf, sizeof(buf), "%s/crtbegin.o", compiler_crt_dir);
    args.push_back(stringtab(c->opt->strtab, buf));
  }
  else if(!bsd)
  {
    // The crtbegin object runtime selection checks for.
    snprintf(buf, sizeof(buf), "%s/%s", compiler_crt_dir,
      crt_object_name(c->opt));
    args.push_back(stringtab(c->opt->strtab, buf));
  }
  else if(c->opt->staticbin && !is_dragonfly)
  {
    snprintf(buf, sizeof(buf), "%s/crtbeginT.o", compiler_crt_dir);
    args.push_back(stringtab(c->opt->strtab, buf));
  }
  else
  {
    // Non-PIE dynamic (FreeBSD), or static on DragonFly (no crtbeginT.o
    // exists; gcc's own -static link uses plain crtbegin.o here).
    snprintf(buf, sizeof(buf), "%s/crtbegin.o", compiler_crt_dir);
    args.push_back(stringtab(c->opt->strtab, buf));
  }

  // Library search paths: --lib-path first, then sysroot, GCC, ponyc/user.
  // runtime_link_order must list these in the same order, or ponyc checks a
  // different runtime than -lponyrt links.
  for(strlist_t* p = c->opt->lib_search_paths; p != NULL; p = strlist_next(p))
  {
    const char* path = strlist_data(p);
    snprintf(buf, sizeof(buf), "-L%s", path);
    args.push_back(stringtab(c->opt->strtab, buf));

    if(!c->opt->staticbin)
    {
      args.push_back("-rpath");
      args.push_back(path);
    }
  }

  for(const char* dir : system_dirs)
  {
    snprintf(buf, sizeof(buf), "-L%s", dir);
    args.push_back(stringtab(c->opt->strtab, buf));

    if(dir == system_rpath)
    {
      args.push_back("-rpath");
      args.push_back(dir);
    }
  }

  // Add ponyc lib paths and user lib paths.
  for(size_t i = 0; i < c->lib_path_count; i++)
  {
    const char* path = c->lib_paths[i];
    snprintf(buf, sizeof(buf), "-L%s", path);
    args.push_back(stringtab(c->opt->strtab, buf));

    if(!c->opt->staticbin)
    {
      args.push_back("-rpath");
      args.push_back(path);
    }
  }

  // Standard system library fallback paths. The paths above cover
  // distro-specific locations (libc_crt_dir, gcc_lib_dir, etc.) but miss
  // common install locations like /usr/local/lib (where libraries built
  // from source typically go) and /lib (separate from /usr/lib on systems
  // that haven't done the /usr merge). Without these, -l flags for
  // libraries in these locations fail. No -rpath needed since the runtime
  // linker already knows these paths.
  {
    // /usr/lib is intentionally absent. On non-multilib hosts
    // libc_crt_dir already covers it (directly, or via a multiarch
    // subdirectory of /usr/lib like /usr/lib/x86_64-linux-gnu). On
    // multilib RPM hosts (Fedora, RHEL) libc_crt_dir resolves to
    // /usr/lib64 because /usr/lib holds the 32-bit toolchain, and
    // adding /usr/lib here would inject wrong-arch libraries into
    // a 64-bit link.
    const char* fallback_dirs[] = {
      "%s/lib",
      "%s/usr/local/lib",
      "%s/lib64",
      "%s/usr/lib64",
      "%s/usr/local/lib64",
    };

    struct stat st;
    for(size_t i = 0;
      i < sizeof(fallback_dirs) / sizeof(fallback_dirs[0]); i++)
    {
      snprintf(buf, sizeof(buf), fallback_dirs[i], sysroot);
      if(stat(buf, &st) == 0 && S_ISDIR(st.st_mode))
      {
        char lbuf[PATH_MAX];
        if(pony_snprintf_fits(snprintf(lbuf, sizeof(lbuf), "-L%s", buf),
          sizeof(lbuf)))
          args.push_back(stringtab(c->opt->strtab, lbuf));
      }
    }
  }

  // Nix library paths. Nix store paths are not in the runtime linker's
  // default search, so each gets both -L and -rpath.
  {
    nixenv_t nix;
    if(nixenv_probe_target(c->opt, &nix))
    {
      for(size_t i = 0; i < nix.lib_dir_count; i++)
      {
        snprintf(buf, sizeof(buf), "-L%s", nix.lib_dirs[i]);
        args.push_back(stringtab(c->opt->strtab, buf));

        if(!c->opt->staticbin)
        {
          args.push_back("-rpath");
          args.push_back(nix.lib_dirs[i]);
        }
      }
    }
  }

#if defined(PONY_SANITIZER)
  // Sanitizer runtime. When ponyc is built with sanitizers, libponyrt's C code
  // is instrumented, so the executable references __asan_*/ubsan symbols and
  // must link the sanitizer runtime. PONY_SANITIZER_LINK_ARGS is the exact
  // fragment the compiler driver emits for -fsanitize=<PONY_SANITIZER>, captured
  // at ponyc build time (see the PONY_SANITIZERS_ENABLED block in the top-level
  // CMakeLists.txt). Its contents are compiler- and platform-specific:
  //   - Linux clang: whole-archived clang_rt static archives + --dynamic-list
  //     + a few syslibs.
  //   - Linux gcc: libasan_preinit.o + shared -lasan/-lubsan.
  //   - FreeBSD base clang: the asan_static + asan clang_rt archives, each
  //     whole-archived, then --export-dynamic and
  //     --no-as-needed -lpthread -lrt -lm -lexecinfo.
  // The clang_rt archive paths are absolute on the build machine.
  //
  // This function serves the Linux and FreeBSD branches of link_exe — the
  // native ELF sanitizer builds that reach embedded LLD. macOS native
  // sanitizer builds use the same captured fragment but splice it in
  // link_exe_lld_macho (see that function's sanitizer block). DragonFly and
  // OpenBSD native sanitizer builds are rejected at configure time, so they
  // never reach this splice; it is gated on the targets explicitly rather than
  // relying on link_exe's routing alone. The !is_cross_compiling gate
  // additionally keeps the host-arch-absolute fragment out of any cross link
  // routed here.
  //
  // The fragment is spliced as one contiguous block before the bitcode inputs.
  // That order is correct for every piece on both platforms: objects and static
  // archives that provide symbols (clang's whole-archived clang_rt, gcc's
  // preinit object) must precede the instrumented object/runtime so their
  // members are pulled in, and shared libraries (gcc's -lasan/-lubsan, FreeBSD
  // clang's -lrt/-lpthread/-lm/-lexecinfo) are position-insensitive (DT_NEEDED),
  // so emitting them here rather than after the object is harmless. Any
  // linker-state flags in the fragment (clang's --no-as-needed, FreeBSD clang's
  // --export-dynamic) either re-assert the ELF linker's default state or set a
  // whole-link property the sanitizer runtime needs, so their position in the
  // fragment is immaterial. Pieces ponyc also emits after the object (FreeBSD's
  // -lpthread/-lm/-lexecinfo) simply appear twice, harmlessly.
  //
  // Bare -l fragments (gcc's -lasan/-lubsan, FreeBSD's -lrt/-lpthread/-lm/
  // -lexecinfo — not absolute paths) resolve via the -L search paths ponyc
  // already emits earlier in this function: on Linux the gcc lib dir and the
  // standard system fallbacks, on FreeBSD the -L<libc_crt_dir> (/usr/lib) push.
  // Don't drop those without accounting for the sanitizer runtime.
  if((target_is_linux(c->opt->triple) || target_is_freebsd(c->opt->triple))
    && !is_cross_compiling(c->opt))
  {
    for(size_t i = 0; i < PONY_SANITIZER_LINK_ARGS_COUNT; i++)
      args.push_back(PONY_SANITIZER_LINK_ARGS[i]);
  }
#endif

#if defined(PONY_COVERAGE)
  // Coverage runtime (libgcov). When ponyc is built with gcc coverage
  // (-fprofile-arcs), libponyrt's C objects carry gcov constructors that
  // reference __gcov_init/__gcov_exit from gcc's libgcov, so every Pony program
  // ponyc links needs libgcov on the link line (issue #5434).
  // PONY_COVERAGE_LINK_ARGS is the fragment the gcc driver emits for
  // -fprofile-arcs — just -lgcov — captured at ponyc build time (see the
  // coverage capture block in the top-level CMakeLists.txt). It is defined only
  // in gcc coverage builds; clang coverage (-fprofile-instr-generate) links
  // fine without a splice, so this code is absent there.
  //
  // Gated to the native ELF targets where gcc coverage is allowed and reaches
  // embedded LLD: Linux, FreeBSD, and DragonFly. Unlike the sanitizer gate
  // above, DragonFly is INCLUDED — coverage is allowed there (sanitizers are
  // not), and DragonFly only builds ponyc with gcc, so it is the platform that
  // needs this most. OpenBSD coverage is rejected at configure time; macOS and
  // Windows are not gcc-coverage paths. !is_cross_compiling keeps the host
  // fragment out of any cross link routed here.
  //
  // -lgcov is a bare archive reference, resolved via the gcc lib -L path ponyc
  // already emits earlier in this function (the same dir libgcov.a and the gcc
  // sanitizer libs live in). Position is immaterial: LLD resolves __gcov_init
  // from libgcov.a whether -lgcov precedes or follows the instrumented libponyrt
  // archive, so splicing here (before the bitcode inputs, alongside the
  // sanitizer fragment) is fine.
  if((target_is_linux(c->opt->triple) || target_is_freebsd(c->opt->triple)
    || target_is_dragonfly(c->opt->triple)) && !is_cross_compiling(c->opt))
  {
    for(size_t i = 0; i < PONY_COVERAGE_LINK_ARGS_COUNT; i++)
      args.push_back(PONY_COVERAGE_LINK_ARGS[i]);
  }
#endif

  // LTO optimization level. lld auto-detects full vs thin LTO from the
  // bitcode content: regular bitcode triggers full LTO, bitcode with
  // ThinLTO summary indices triggers ThinLTO.
  args.push_back(c->opt->release ? "--lto-O3" : "--lto-O0");

  if(c->opt->release && target_is_linux(c->opt->triple) &&
    target_is_x86(c->opt->triple) && !target_is_ilp32(c->opt->triple))
  {
    args.push_back("--mllvm=-use-registers-for-deopt-values");
    args.push_back("--mllvm=-fixup-allow-gcptr-in-csr");
  }

  // Bitcode partition files.
  for(size_t i = 0; i < bc_count; i++)
    args.push_back(bc_files[i]);

  // C shim objects (gencshim), in deterministic module-walk order. Objects are
  // always fully included, so they sit after the bitcode partitions and before
  // the user libraries that may satisfy their references.
  size_t c_object_count = program_c_object_count(program);
  for(size_t i = 0; i < c_object_count; i++)
    args.push_back(program_c_object_at(program, i));

  // User libraries.
  size_t lib_count = program_lib_count(program);
  for(size_t i = 0; i < lib_count; i++)
  {
    const char* lib = program_lib_at(program, i);
    if(is_path_absolute(lib))
    {
      args.push_back(lib);
    }
    else
    {
      snprintf(buf, sizeof(buf), "-l%s", lib);
      args.push_back(stringtab(c->opt->strtab, buf));
    }
  }

  // Pony runtime.
  if(!c->runtime_bitcode_merged)
  {
    if(runtime_archive != NULL)
      args.push_back(runtime_archive);
    else
      args.push_back(runtime_link_name(c->opt, bsd));
  }

  args.push_back("-lpthread");
  args.push_back("-lm");
  if(is_freebsd)
  {
    // dlopen is in libc and there's no libatomic on FreeBSD. backtrace() is
    // in libexecinfo; the static libexecinfo.a additionally needs libelf.
    args.push_back("-lexecinfo");
    if(c->opt->staticbin)
      args.push_back("-lelf");
  }
  else if(is_dragonfly)
  {
    // dlopen is in libc. backtrace() is in libexecinfo. libatomic isn't
    // shipped in base — it comes from pkg gcc (libgcc_s's adjacent
    // libatomic) or cxx_atomics. The pkg-gcc nested layout puts libatomic
    // at the gcc-root dir added above, so -latomic resolves there. The
    // base-gcc flat fallback has no libatomic; the link will fail
    // alongside the missing -lgcc_s — the user has already been warned
    // that the flat fallback isn't a complete toolchain.
    // DragonFly's libexecinfo has no libelf dependency, so -lelf isn't
    // needed even for static links (and no libelf is installed anyway).
    args.push_back("-lexecinfo");
    args.push_back("-latomic");
  }
  else if(is_openbsd)
  {
    // dlopen is in libc and there's no libatomic in base (matching FreeBSD).
    // No -ldl, no -latomic, and no -lexecinfo HERE — backtrace() is in
    // libexecinfo, but libexecinfo.a's new_handler.o defines
    // std::{get,set}_new_handler as strong T symbols, and libc++abi.a's
    // cxa_*_handlers.o do too. If -lexecinfo precedes -lc++abi in the
    // command line, both .o files get pulled in and lld rejects the
    // duplicate. We avoid this by emitting -lexecinfo inside the runtime
    // block below, after -lc++abi. No -lelf even for static links —
    // libexecinfo.a has no libelf dependency (libelf.a does exist on
    // OpenBSD 7.8, but nothing here uses it).
  }
  else
  {
    args.push_back("-ldl");
    args.push_back("-latomic");
  }

  // ARM-specific exclude-libs.
  if(target_is_arm(c->opt->triple))
  {
    args.push_back("--exclude-libs");
    args.push_back("libgcc.a");
    args.push_back("--exclude-libs");
    args.push_back("libgcc_real.a");
    args.push_back("--exclude-libs");
    args.push_back("libgnustl_shared.so");
    args.push_back("--exclude-libs");
    args.push_back("libunwind.a");
  }

  // GCC runtime and libc linkage.
  if(is_openbsd)
  {
    // OpenBSD's base toolchain is clang + compiler-rt, not gcc. _Unwind_*
    // symbols (used by Pony's backtrace path through libexecinfo) come
    // from libcompiler_rt, not libgcc/libgcc_s/libunwind — libunwind has
    // no standalone library on OpenBSD; its objects are bundled into
    // libcompiler_rt and libexecinfo.a. Base cc -v uses a
    // `-lcompiler_rt -lc -lcompiler_rt` sandwich so libc and compiler_rt
    // can cross-reference; we wrap it in --start-group/--end-group to
    // make ordering between libc and compiler_rt not load-bearing.
    //
    // Library order inside the group is load-bearing in a way -lpthread/
    // -lm aren't:
    //   -lc++abi    — operator new/delete (weak in stdlib_new_delete.o)
    //                 plus std::{get,set}_new_handler (strong in
    //                 cxa_*_handlers.o). libponyc-standalone aggregates
    //                 LLVM/libc++ object code that requires operator new.
    //   -lexecinfo  — backtrace(); must come AFTER -lc++abi because
    //                 libexecinfo.a's new_handler.o defines
    //                 std::{get,set}_new_handler as strong T symbols too,
    //                 and lld rejects the duplicate if both .o files end
    //                 up in the link. With -lc++abi first, the new_handler
    //                 symbols resolve from libc++abi and libexecinfo's
    //                 new_handler.o is never pulled in.
    //   -lcompiler_rt -lc -lcompiler_rt — the base-cc sandwich for libc
    //                 and the unwinder/builtins.
    args.push_back("--start-group");
    args.push_back("-lc++abi");
    args.push_back("-lexecinfo");
    args.push_back("-lcompiler_rt");
    args.push_back("-lc");
    args.push_back("-lcompiler_rt");
    args.push_back("--end-group");
  }
  else if(c->opt->staticbin)
  {
    args.push_back("--start-group");
    args.push_back("-lgcc");
    args.push_back("-lgcc_eh");
    args.push_back("-lc");
    args.push_back("--end-group");
    // libssp_nonshared is a glibc artifact; the BSDs have no such library.
    if(!target_is_bsd(c->opt->triple))
      args.push_back("-lssp_nonshared");
  }
  else
  {
    args.push_back("-lgcc");
    args.push_back("--as-needed");
    args.push_back("-lgcc_s");
    args.push_back("--no-as-needed");
    args.push_back("-lc");
    // On i386 with PIC, GCC emits calls to __stack_chk_fail_local (a
    // hidden PLT-local stub) rather than the libc-provided
    // __stack_chk_fail. libssp_nonshared.a provides it. This is
    // i386-specific — ARM and other ILP32 targets use the standard
    // __stack_chk_fail symbol.
    if(target_triple.getArch() == llvm::Triple::x86
      && !target_is_bsd(c->opt->triple))
      args.push_back("-lssp_nonshared");
  }

  // CRT finalization objects.
  if(is_openbsd)
  {
    // OpenBSD uses plain crtend.o for both PIE and static (matching the
    // crtbegin.o choice above; base cc -v never selects crtendS.o on
    // OpenBSD even though the S variant exists in /usr/lib).
    snprintf(buf, sizeof(buf), "%s/crtend.o", compiler_crt_dir);
    args.push_back(stringtab(c->opt->strtab, buf));
  }
  else if(pie)
  {
    snprintf(buf, sizeof(buf), "%s/crtendS.o", compiler_crt_dir);
    args.push_back(stringtab(c->opt->strtab, buf));
  }
  else
  {
    // Static or non-PIE dynamic (FreeBSD/DragonFly): plain crtend.o.
    snprintf(buf, sizeof(buf), "%s/crtend.o", compiler_crt_dir);
    args.push_back(stringtab(c->opt->strtab, buf));
  }

  // OpenBSD doesn't ship crtn.o — see the crti.o skip earlier.
  if(!is_openbsd)
  {
    snprintf(buf, sizeof(buf), "%s/crtn.o", libc_crt_dir);
    args.push_back(stringtab(c->opt->strtab, buf));
  }

  // The linker script (src/libponyrt/gc/pony_sections.ld) places the compiler's
  // type descriptors and its other constants where the runtime can find their
  // bounds.
  std::string script_path = std::string(file_exe) + ".ponyc.ld";

  int err = write_text(script_path, PONY_SECTIONS_LINKER_SCRIPT);

  if(err != 0)
  {
    if(err > 0)
      errorf(c->opt->check.errors, NULL,
        "failed to write linker script %s: %s", script_path.c_str(),
        strerror(err));
    else
      errorf(c->opt->check.errors, NULL, "failed to write linker script %s",
        script_path.c_str());

    unlink(script_path.c_str());
    return false;
  }

  link_inputs_t script_inputs = *inputs;
  script_inputs.linker_script = script_path.c_str();

  args.push_back("-T");
  args.push_back(script_path.c_str());

  args.push_back("-o");
  args.push_back(file_exe);

  // Log the command if verbose.
  if(c->opt->verbosity >= VERBOSITY_TOOL_INFO)
  {
    std::string cmd;
    for(size_t i = 0; i < args.size(); i++)
    {
      if(i > 0) cmd += " ";
      cmd += args[i];
    }
    fprintf(stderr, "%s\n", cmd.c_str());
  }

  // The link job removes the script, but run_link can fail before the job lists
  // the script for removal, so remove it after any failure.
  bool linked = run_link(c, file_exe, args, &script_inputs, NULL, false);
  if(!linked)
    unlink(script_path.c_str());

  return linked;
}

// The first of usr/lib and usr/include that is not a directory under `root`,
// or NULL when both are, which makes `root` a macOS SDK. A path too long to
// build counts as missing; set `too_long` to tell that case apart.
static const char* macos_sdk_missing_dir(const char* root, bool* too_long)
{
  const char* dirs[] = { "usr/lib", "usr/include" };
  char path[PATH_MAX];
  struct stat st;
  *too_long = false;

  for(size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++)
  {
    int written = snprintf(path, sizeof(path), "%s/%s", root, dirs[i]);

    if((written < 0) || ((size_t)written >= sizeof(path)))
    {
      *too_long = true;
      return dirs[i];
    }

    if((stat(path, &st) != 0) || !S_ISDIR(st.st_mode))
      return dirs[i];
  }

  return NULL;
}

static bool is_macos_sdk_root(const char* root)
{
  bool too_long;
  return macos_sdk_missing_dir(root, &too_long) == NULL;
}

static const char* find_macos_sdk_root(strtable_t* strtab)
{
  // Cache the discovered path as a raw string (not interned) so the expensive
  // xcrun probe runs only once per process, but intern into the caller's table
  // on every call. Each compilation has its own interned-string table, so
  // caching an interned pointer would dangle once the first compilation's table
  // is freed.
  static char cached_path[PATH_MAX];
  static bool searched = false;
  static bool found = false;

  if(searched)
    return found ? stringtab(strtab, cached_path) : NULL;
  searched = true;

  char sdk_path[PATH_MAX];

  // Try xcrun first.
  FILE* f = popen("xcrun --show-sdk-path 2>/dev/null", "r");
  if(f != NULL)
  {
    if(fgets(sdk_path, sizeof(sdk_path), f) != NULL)
    {
      // Strip trailing newline.
      size_t len = strlen(sdk_path);
      if(len > 0 && sdk_path[len - 1] == '\n')
        sdk_path[len - 1] = '\0';

      if(is_macos_sdk_root(sdk_path))
      {
        strncpy(cached_path, sdk_path, sizeof(cached_path) - 1);
        cached_path[sizeof(cached_path) - 1] = '\0';
        found = true;
        pclose(f);
        return stringtab(strtab, cached_path);
      }
    }
    pclose(f);
  }

  // Hardcoded fallback.
  const char* fallback = "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk";

  if(is_macos_sdk_root(fallback))
  {
    strncpy(cached_path, fallback, sizeof(cached_path) - 1);
    cached_path[sizeof(cached_path) - 1] = '\0';
    found = true;
    return stringtab(strtab, cached_path);
  }

  return NULL;
}

const char* macos_sdk_root(pass_opt_t* opt, errors_t* errors)
{
  if(opt->sysroot != NULL && opt->sysroot[0] != '\0')
  {
    bool too_long;
    const char* missing = macos_sdk_missing_dir(opt->sysroot, &too_long);

    if(missing == NULL)
      return stringtab(opt->strtab, opt->sysroot);

    if(too_long)
    {
      // The fixed text goes first: errorf cuts a message at 1024 bytes.
      errorf(errors, NULL, "sysroot is too long: '%s'", opt->sysroot);
    } else {
      errorf(errors, NULL, "sysroot '%s' is not a macOS SDK: it has no %s "
        "directory", opt->sysroot, missing);
    }

    return NULL;
  }

  const char* sdk_root = find_macos_sdk_root(opt->strtab);

  if(sdk_root == NULL)
    errorf(errors, NULL,
      "could not find the macOS SDK\n"
      "  Install Xcode or CommandLineTools, or pass --sysroot=<SDK path>");

  return sdk_root;
}

static const char* macho_arch_name(compile_t* c)
{
  llvm::Triple triple(c->opt->triple);

  switch(triple.getArch())
  {
    case llvm::Triple::aarch64: return "arm64";
    case llvm::Triple::x86_64: return "x86_64";
    default: return NULL;
  }
}

// A version in the three-component form -platform_version takes.
static const char* macho_version_string(compile_t* c,
  const llvm::VersionTuple& ver)
{
  char buf[32];
  snprintf(buf, sizeof(buf), "%u.%u.%u", ver.getMajor(),
    ver.getMinor().value_or(0), ver.getSubminor().value_or(0));
  return stringtab(c->opt->strtab, buf);
}

static const char* macho_platform_version(compile_t* c)
{
  llvm::Triple triple(c->opt->triple);

  // getMacOSXVersion reports 10.4 for a triple with no version, so check for
  // one first.
  if(triple.getOSVersion().getMajor() == 0)
    return NULL;

  // A darwin triple carries the Darwin version, not the macOS version.
  llvm::VersionTuple ver;
  if(!triple.getMacOSXVersion(ver))
    return NULL;

  return macho_version_string(c, ver);
}

// The SDK version recorded in the program. System libraries compare it at
// run time to select behaviors. Like clang, use the deployment target when
// the SDK has no valid SDKSettings.json: with 0.0.0, every such comparison
// selects the oldest behavior.
static const char* macho_sdk_version(compile_t* c, const char* sdk_root,
  const char* platform_ver)
{
  auto info = clang::parseDarwinSDKInfo(*llvm::vfs::getRealFileSystem(),
    sdk_root);

  if(!info)
  {
    llvm::consumeError(info.takeError());
    fprintf(stderr,
      "Warning: %s/SDKSettings.json is not valid SDK settings; recording the"
      " deployment target %s as the SDK version.\n", sdk_root, platform_ver);
    return platform_ver;
  }

  if(!info->has_value())
    return platform_ver;

  return macho_version_string(c, (*info)->getVersion());
}

static bool link_exe_lld_macho(compile_t* c, const link_inputs_t* inputs)
{
  ast_t* program = inputs->program;
  const char** bc_files = inputs->bc_files;
  size_t bc_count = inputs->bc_count;
  errors_t* errors = c->opt->check.errors;

  const char* file_exe =
    suffix_filename(c, c->opt->output, "", c->filename, "");

  if(c->opt->verbosity >= VERBOSITY_MINIMAL)
    fprintf(stderr, "Linking %s\n", file_exe);

  const char* macho_arch = macho_arch_name(c);
  if(macho_arch == NULL)
  {
    errorf(errors, NULL,
      "unsupported architecture for embedded LLD Mach-O: %s", c->opt->triple);
    return false;
  }

  const char* platform_ver = macho_platform_version(c);
  if(platform_ver == NULL)
  {
    errorf(errors, NULL,
      "could not determine macOS platform version from triple: %s",
      c->opt->triple);
    return false;
  }

  const char* sdk_root = macos_sdk_root(c->opt, errors);
  if(sdk_root == NULL)
    return false;

  // Build argument vector.
  std::vector<const char*> args;
  char buf[PATH_MAX];

  args.push_back("ld64.lld");
  args.push_back("-execute");
  args.push_back("-arch");
  args.push_back(macho_arch);

  args.push_back("-platform_version");
  args.push_back("macos");
  args.push_back(platform_ver);
  args.push_back(macho_sdk_version(c, sdk_root, platform_ver));

  // Without a syslibroot, lld resolves libSystem's re-exported libraries,
  // such as /usr/lib/system/libsystem_kernel.dylib, on the disk of the machine
  // ponyc runs on, and those are built for that machine's macOS, not the one
  // ponyc links for.
  args.push_back("-syslibroot");
  args.push_back(sdk_root);

  // --lib-path entries first, before SDK and other auto-discovered paths.
  for(strlist_t* p = c->opt->lib_search_paths; p != NULL; p = strlist_next(p))
  {
    const char* path = strlist_data(p);
    snprintf(buf, sizeof(buf), "-L%s", path);
    args.push_back(stringtab(c->opt->strtab, buf));
  }

  // SDK library path. lld also searches it through -syslibroot, but only after
  // every -L path, so name it here, ahead of the -L paths that follow.
  snprintf(buf, sizeof(buf), "-L%s/usr/lib", sdk_root);
  args.push_back(stringtab(c->opt->strtab, buf));

  // Ponyc lib paths and user lib paths.
  for(size_t i = 0; i < c->lib_path_count; i++)
  {
    const char* path = c->lib_paths[i];
    snprintf(buf, sizeof(buf), "-L%s", path);
    args.push_back(stringtab(c->opt->strtab, buf));
  }

  // Standard library fallback paths for Homebrew and other system
  // locations. The SDK path above only covers the Xcode/CLT SDK; libraries
  // installed via Homebrew or from source end up in these locations. They
  // hold the build machine's libraries, so a cross build leaves them out.
  if(!is_cross_compiling(c->opt))
  {
    const char* fallback_dirs[] = {
      "/opt/homebrew/lib",
      "/usr/local/lib",
    };

    struct stat st;
    for(size_t i = 0;
      i < sizeof(fallback_dirs) / sizeof(fallback_dirs[0]); i++)
    {
      if(stat(fallback_dirs[i], &st) == 0 && S_ISDIR(st.st_mode))
      {
        snprintf(buf, sizeof(buf), "-L%s", fallback_dirs[i]);
        args.push_back(stringtab(c->opt->strtab, buf));
      }
    }
  }

  // Nix library paths (macOS). Nix-installed libraries live under
  // /nix/store; NIX_LDFLAGS carries their -L paths. No -rpath — Mach-O
  // rpath semantics differ from ELF, and Nix sets install names at
  // build time.
  {
    nixenv_t nix;
    if(nixenv_probe_target(c->opt, &nix))
    {
      for(size_t i = 0; i < nix.lib_dir_count; i++)
      {
        snprintf(buf, sizeof(buf), "-L%s", nix.lib_dirs[i]);
        args.push_back(stringtab(c->opt->strtab, buf));
      }
    }
  }

  // LTO optimization level. ld64.lld defaults to --lto-O=2; set explicitly
  // so debug builds get O0 and release builds get O3.
  args.push_back(c->opt->release ? "--lto-O3" : "--lto-O0");

  // Tell lld where to persist LTO object files so dsymutil can read them.
  // Without this, lld writes them to a temporary file and deletes it before
  // dsymutil runs, losing all debug symbols from bitcode-compiled code.
  char lto_obj_path[PATH_MAX];
  bool have_lto_obj_path = false;
  if(!c->opt->strip_debug)
  {
    snprintf(lto_obj_path, sizeof(lto_obj_path),
      "%s.lto_objects", file_exe);
    args.push_back("-object_path_lto");
    args.push_back(lto_obj_path);
    have_lto_obj_path = true;
  }

  // Bitcode partition files. ld64.lld auto-detects ThinLTO when the bitcode
  // contains summary indices, and uses full LTO for regular bitcode.
  for(size_t i = 0; i < bc_count; i++)
    args.push_back(bc_files[i]);

  // C shim objects (gencshim), in deterministic module-walk order. Objects are
  // always fully included, so they sit after the bitcode partitions and before
  // the user libraries that may satisfy their references.
  size_t c_object_count = program_c_object_count(program);
  for(size_t i = 0; i < c_object_count; i++)
    args.push_back(program_c_object_at(program, i));

  // User libraries.
  size_t lib_count = program_lib_count(program);
  for(size_t i = 0; i < lib_count; i++)
  {
    const char* lib = program_lib_at(program, i);
    if(is_path_absolute(lib))
    {
      args.push_back(lib);
    }
    else
    {
      snprintf(buf, sizeof(buf), "-l%s", lib);
      args.push_back(stringtab(c->opt->strtab, buf));
    }
  }

#if defined(PONY_SANITIZER)
  // Sanitizer runtime. The fragment captured at configure time
  // (PONY_SANITIZER_LINK_ARGS) contains the Apple clang driver's sanitizer
  // additions: an absolute path to the clang_rt dylib plus -rpath entries.
  // Apple clang folds UBSan into ASan when both are enabled, so
  // -fsanitize=address,undefined produces the same fragment as address alone.
  // The fragment uses Mach-O linker flags compatible with ld64.lld.
  // Only splice for native builds — the host-arch-absolute paths are wrong
  // for cross links.
  if(target_is_macosx(c->opt->triple) && !is_cross_compiling(c->opt))
  {
    for(size_t i = 0; i < PONY_SANITIZER_LINK_ARGS_COUNT; i++)
      args.push_back(PONY_SANITIZER_LINK_ARGS[i]);
  }
#endif

  // System library and Pony runtime.
  args.push_back("-lSystem");

  if(!c->runtime_bitcode_merged)
  {
    // macOS has no separate PIC runtime library — all code is PIC by default.
    args.push_back("-lponyrt");
  }
  else
  {
    // When runtime bitcode is merged into the program, LTO may internalize
    // PONY_API functions that nothing in the program itself calls. Shared
    // libraries loaded at runtime (e.g. test fixtures, FFI plugins) need
    // these symbols to be visible. Tell the Mach-O linker to keep them.
    args.push_back("-export_dynamic");
  }

  args.push_back("-o");
  args.push_back(file_exe);

  // Log the command if verbose.
  if(c->opt->verbosity >= VERBOSITY_TOOL_INFO)
  {
    std::string cmd;
    for(size_t i = 0; i < args.size(); i++)
    {
      if(i > 0) cmd += " ";
      cmd += args[i];
    }
    fprintf(stderr, "%s\n", cmd.c_str());
  }

  return run_link(c, file_exe, args, inputs,
    have_lto_obj_path ? lto_obj_path : NULL, !c->opt->strip_debug);
}
#endif

const char* runtime_target_label(compile_t* c)
{
  // Name the C library and the CPU when the triple doesn't: a default triple
  // names glibc on a musl host, and on ARM the CPU sets the architecture
  // version a runtime must not exceed.
  bool show_libc = target_libc_is_musl(c->opt) &&
    (strstr(c->opt->triple, "musl") == NULL);
  bool show_cpu = target_is_arm32(c->opt->triple) &&
    (c->opt->cpu != NULL) && (c->opt->cpu[0] != '\0');
  printbuf_t* buf = printbuf_new();
  printbuf(buf, "%s%s%s%s", c->opt->triple,
    show_libc ? " (musl C library)" : "", show_cpu ? " on CPU " : "",
    show_cpu ? c->opt->cpu : "");
  const char* label = stringtab(c->opt->strtab, buf->m);
  printbuf_free(buf);
  return label;
}

void runtime_dirs_error(errors_t* errors, const char* heading,
  strlist_t* lines)
{
  errorframe_t frame = NULL;
  errorframe(&frame, NULL, 0, 0, "%s", heading);

  for(strlist_t* p = lines; p != NULL; p = strlist_next(p))
    errorframe(&frame, NULL, 0, 0, "    %s", strlist_data(p));

  errorframe_report(&frame, errors);
}

const char* ponyc_own_runtime_triple()
{
#ifdef PONY_OWN_RUNTIME_TRIPLE
  return PONY_OWN_RUNTIME_TRIPLE;
#else
  return NULL;
#endif
}

#ifndef PLATFORM_IS_POSIX_BASED
bool static_runtime_serves_target(compile_t* c, strlist_t** refused)
{
  (void)c;
  (void)refused;
  return false;
}
#endif

bool target_libc_is_musl(pass_opt_t* opt)
{
  llvm::Triple triple(opt->triple);

  // Musl exists only on Linux.
  if(!triple.isOSLinux())
    return false;

  // An explicit --triple names the target's C library.
  if(opt->user_triple)
    return triple.isMusl();

  // A default triple that names musl is correct. The vendored LLVM names gnu
  // on most musl hosts too, so for a gnu triple, look for the C library that
  // the link uses.
  if(triple.isMusl())
    return true;

#ifdef PLATFORM_IS_POSIX_BASED
  return linked_libc_is_musl(opt);
#else
  return false;
#endif
}

#ifdef PLATFORM_IS_WINDOWS
static bool spawn_ponylink(compile_t* c, const char* file_exe,
  std::vector<const char*>& args)
{
  errors_t* errors = c->opt->check.errors;

  for(const char* arg : args)
  {
    if(has_line_break(arg))
    {
      errorf(errors, NULL,
        "can't link: a linker argument contains a line break: %s", arg);
      return false;
    }
  }

  std::string args_path = std::string(file_exe) + ".lldargs";
  FILE* args_file = ponyint_create_file(args_path.c_str(), 0600,
    PONY_CREATE_TEXT);
  if(args_file == NULL)
  {
    errorf(errors, NULL, "unable to create linker args file: %s: %s",
      args_path.c_str(), strerror(errno));
    return false;
  }

  for(size_t i = 0; i < args.size(); i++)
    fprintf(args_file, "%s\n", args[i]);

  bool write_failed = (ferror(args_file) != 0);
  int err = 0;

  if(fclose(args_file) != 0)
    err = (errno != 0) ? errno : -1;
  else if(write_failed)
    err = -1;

  if(err != 0)
  {
    if(err > 0)
      errorf(errors, NULL, "failed to write linker args file: %s: %s",
        args_path.c_str(), strerror(err));
    else
      errorf(errors, NULL, "failed to write linker args file: %s",
        args_path.c_str());

    _unlink(args_path.c_str());
    return false;
  }

  char exe_dir[MAX_PATH];
  if(!get_compiler_exe_directory(exe_dir, c->opt->argv0))
  {
    errorf(errors, NULL, "unable to locate ponyc directory for ponylink");
    _unlink(args_path.c_str());
    return false;
  }

  char ponylink_path[MAX_PATH];
  snprintf(ponylink_path, sizeof(ponylink_path), "%sponylink.exe", exe_dir);

  if(GetFileAttributesA(ponylink_path) == INVALID_FILE_ATTRIBUTES)
  {
    errorf(errors, NULL, "ponylink not found at %s", ponylink_path);
    _unlink(args_path.c_str());
    return false;
  }

  // Build a command line: "ponylink.exe" "argsfile"
  std::string cmdline = std::string("\"") + ponylink_path + "\" \""
    + args_path + "\"";

  STARTUPINFOA si;
  ZeroMemory(&si, sizeof(si));
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi;
  ZeroMemory(&pi, sizeof(pi));

  if(!CreateProcessA(ponylink_path, (LPSTR)cmdline.c_str(),
    NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi))
  {
    errorf(errors, NULL, "unable to start ponylink at %s", ponylink_path);
    _unlink(args_path.c_str());
    return false;
  }

  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD exit_code = 1;
  GetExitCodeProcess(pi.hProcess, &exit_code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);

  _unlink(args_path.c_str());

  if(exit_code != 0)
  {
    errorf(errors, NULL,
      "ponylink failed (exit %lu); check linker errors above",
      (unsigned long)exit_code);
    return false;
  }

  return true;
}

static bool link_exe_lld_coff(compile_t* c, ast_t* program,
  const char** bc_files, size_t bc_count)
{
  errors_t* errors = c->opt->check.errors;

  vcvars_t vcvars;

  if(!vcvars_get(c->opt, &vcvars, errors))
  {
    errorf(errors, NULL, "unable to link: no vcvars");
    return false;
  }

  const char* file_exe = suffix_filename(c, c->opt->output, "", c->filename,
    ".exe");

  if(c->opt->verbosity >= VERBOSITY_MINIMAL)
    fprintf(stderr, "Linking %s\n", file_exe);

#ifdef _M_ARM64
  const char* arch = "ARM64";
#elif defined(_M_X64)
  const char* arch = "x64";
#else
  const char* arch = "";
#endif

  // Build argument vector.
  std::vector<const char*> args;
  char buf[MAX_PATH + 32];

  args.push_back("lld-link");
  args.push_back("/DEBUG");
  args.push_back("/NOLOGO");

  snprintf(buf, sizeof(buf), "/MACHINE:%s", arch);
  args.push_back(stringtab(c->opt->strtab, buf));

  args.push_back("/ignore:4099");

  snprintf(buf, sizeof(buf), "/OUT:%s", file_exe);
  args.push_back(stringtab(c->opt->strtab, buf));

  // LTO optimization level. lld-link auto-detects full vs thin LTO from
  // the bitcode content.
  args.push_back(c->opt->release ? "/opt:lldlto=3" : "/opt:lldlto=0");

  for(size_t i = 0; i < bc_count; i++)
    args.push_back(bc_files[i]);

  // C shim objects (gencshim), in deterministic module-walk order. These are
  // absolute object paths, so they don't depend on the /LIBPATH entries
  // pushed below; only library-name resolution does.
  size_t c_object_count = program_c_object_count(program);
  for(size_t i = 0; i < c_object_count; i++)
    args.push_back(program_c_object_at(program, i));

  // --lib-path entries first, before SDK and other auto-discovered paths.
  for(strlist_t* p = c->opt->lib_search_paths; p != NULL; p = strlist_next(p))
  {
    const char* path = strlist_data(p);
    snprintf(buf, sizeof(buf), "/LIBPATH:%s", path);
    args.push_back(stringtab(c->opt->strtab, buf));
  }

  // UCRT library path (Windows 10+ SDK).
  if(strlen(vcvars.ucrt) > 0)
  {
    snprintf(buf, sizeof(buf), "/LIBPATH:%s", vcvars.ucrt);
    args.push_back(stringtab(c->opt->strtab, buf));
  }

  // Windows SDK kernel32 path.
  snprintf(buf, sizeof(buf), "/LIBPATH:%s", vcvars.kernel32);
  args.push_back(stringtab(c->opt->strtab, buf));

  // MSVC runtime lib path.
  snprintf(buf, sizeof(buf), "/LIBPATH:%s", vcvars.msvcrt);
  args.push_back(stringtab(c->opt->strtab, buf));

  // User library search paths.
  for(size_t i = 0; i < c->lib_path_count; i++)
  {
    const char* path = c->lib_paths[i];
    snprintf(buf, sizeof(buf), "/LIBPATH:%s", path);
    args.push_back(stringtab(c->opt->strtab, buf));
  }

  // User libraries (append .lib suffix for non-absolute paths).
  size_t lib_count = program_lib_count(program);
  for(size_t i = 0; i < lib_count; i++)
  {
    const char* lib = program_lib_at(program, i);
    if(is_path_absolute(lib))
    {
      args.push_back(lib);
    }
    else
    {
      snprintf(buf, sizeof(buf), "%s.lib", lib);
      args.push_back(stringtab(c->opt->strtab, buf));
    }
  }

  // Default Windows system libraries.
  // vcvars.default_libs is a space-separated string; tokenize into
  // individual arguments for embedded LLD.
  char default_libs_copy[MAX_PATH];
  strncpy(default_libs_copy, vcvars.default_libs, MAX_PATH - 1);
  default_libs_copy[MAX_PATH - 1] = '\0';

  char* tok = strtok(default_libs_copy, " ");
  while(tok != NULL)
  {
    args.push_back(stringtab(c->opt->strtab, tok));
    tok = strtok(NULL, " ");
  }

  // Pony runtime.
  if(!c->runtime_bitcode_merged)
  {
    args.push_back("libponyrt.lib");
  }

  // Log the command if verbose.
  if(c->opt->verbosity >= VERBOSITY_TOOL_INFO)
  {
    std::string cmd;
    for(size_t i = 0; i < args.size(); i++)
    {
      if(i > 0) cmd += " ";
      cmd += args[i];
    }
    fprintf(stderr, "%s\n", cmd.c_str());
  }

  return spawn_ponylink(c, file_exe, args);
}
#endif

static bool link_exe(compile_t* c, const link_inputs_t* inputs)
{
  // Link via ponylink, selecting the LLD driver by target triple. On Linux,
  // FreeBSD, and macOS, native sanitizer builds splice the sanitizer runtime
  // from a fragment captured at ponyc build time. DragonFly and OpenBSD
  // native sanitizer builds are rejected at configure time. Native gcc
  // coverage builds (Linux/FreeBSD/DragonFly) likewise splice the libgcov
  // fragment in link_exe_lld_elf (see its PONY_COVERAGE block).
  // Cross-compilation always uses LLD.
#ifdef PLATFORM_IS_POSIX_BASED
  if(target_is_linux(c->opt->triple))
    return link_exe_lld_elf(c, inputs);

  if(target_is_macosx(c->opt->triple))
    return link_exe_lld_macho(c, inputs);

  // In a sanitizer build, native FreeBSD also routes here: link_exe_lld_elf
  // splices in the captured sanitizer fragment, verified against FreeBSD base
  // clang. Native DragonFly and OpenBSD sanitizer builds are rejected at
  // configure time, so the sanitizer sub-gate admits only native FreeBSD (and
  // any cross link, whose runtime is host-arch-absolute and handled by the
  // !is_cross_compiling gate at the splice).
  bool bsd_embed = target_is_freebsd(c->opt->triple)
    || target_is_dragonfly(c->opt->triple)
    || target_is_openbsd(c->opt->triple);
  if(bsd_embed
#if defined(PONY_SANITIZER)
    && (is_cross_compiling(c->opt) || target_is_freebsd(c->opt->triple))
#endif
    )
  {
    return link_exe_lld_elf(c, inputs);
  }

  errorf(c->opt->check.errors, NULL,
    "ponyc has no linker support for target %s", c->opt->triple);
  return false;
#elif defined(PLATFORM_IS_WINDOWS)
  return link_exe_lld_coff(c, inputs->program, inputs->bc_files,
    inputs->bc_count);
#else
  errorf(c->opt->check.errors, NULL,
    "ponyc has no linker support for target %s", c->opt->triple);
  return false;
#endif
}

static void gen_export_wrapper(compile_t* c, reach_type_t* t,
  reach_method_t* m, const char* export_name, bool is_primitive)
{
  compile_method_t* c_m = (compile_method_t*)m->c_method;

  if(c_m == NULL || c_m->func == NULL)
    return;

  LLVMTypeRef func_type = c_m->func_type;
  unsigned inner_param_count = LLVMCountParamTypes(func_type);

  size_t inner_buf_size = inner_param_count * sizeof(LLVMTypeRef);
  LLVMTypeRef* inner_param_types =
    (LLVMTypeRef*)ponyint_pool_alloc_size(inner_buf_size);
  LLVMGetParamTypes(func_type, inner_param_types);

  LLVMTypeRef ret_type = LLVMGetReturnType(func_type);

  unsigned wrapper_param_count = inner_param_count;
  LLVMTypeRef* wrapper_param_types = inner_param_types;
  size_t wrapper_buf_size = 0;

  if(is_primitive && inner_param_count > 0)
  {
    wrapper_param_count = inner_param_count - 1;

    if(wrapper_param_count > 0)
    {
      wrapper_buf_size = wrapper_param_count * sizeof(LLVMTypeRef);
      wrapper_param_types =
        (LLVMTypeRef*)ponyint_pool_alloc_size(wrapper_buf_size);

      for(unsigned i = 0; i < wrapper_param_count; i++)
        wrapper_param_types[i] = inner_param_types[i + 1];
    }
  }

  LLVMTypeRef wrapper_type = LLVMFunctionType(ret_type, wrapper_param_types,
    wrapper_param_count, false);

  LLVMValueRef wrapper = LLVMAddFunction(c->module, export_name, wrapper_type);
  LLVMSetFunctionCallConv(wrapper, LLVMCCallConv);
  LLVMSetLinkage(wrapper, LLVMExternalLinkage);
  LLVMSetUnnamedAddr(wrapper, false);
  gencall_extend_c_result(c, wrapper, m->result->ast);

  LLVMBasicBlockRef block = LLVMAppendBasicBlockInContext(c->context,
    wrapper, "");
  LLVMPositionBuilderAtEnd(c->builder, block);

  size_t args_size = inner_param_count * sizeof(LLVMValueRef);
  LLVMValueRef* args = (LLVMValueRef*)ponyint_pool_alloc_size(args_size);

  if(is_primitive)
  {
    compile_type_t* c_t = (compile_type_t*)t->c_type;
    args[0] = codegen_resolve_global(c, c_t->instance);

    for(unsigned i = 1; i < inner_param_count; i++)
      args[i] = LLVMGetParam(wrapper, i - 1);
  }
  else
  {
    for(unsigned i = 0; i < inner_param_count; i++)
      args[i] = LLVMGetParam(wrapper, i);
  }

  LLVMValueRef resolved_fn = codegen_resolve_function(c, c_m->func);
  LLVMValueRef result = codegen_call(c, func_type, resolved_fn, args,
    inner_param_count, !c->x86_32 || (m->cap != TK_AT));

  if(LLVMGetTypeKind(ret_type) == LLVMVoidTypeKind)
    LLVMBuildRetVoid(c->builder);
  else
    LLVMBuildRet(c->builder, result);

  ponyint_pool_free_size(inner_buf_size, inner_param_types);

  if(is_primitive && wrapper_buf_size > 0)
    ponyint_pool_free_size(wrapper_buf_size, wrapper_param_types);

  ponyint_pool_free_size(args_size, args);
}

static void gen_wrappers_for_exports(compile_t* c, ast_t* exported_pkg,
  const char* use_name)
{
  for(ast_t* module = ast_child(exported_pkg); module != NULL;
    module = ast_sibling(module))
  {
    for(ast_t* node = ast_child(module); node != NULL;
      node = ast_sibling(node))
    {
      token_id nid = ast_id(node);

      if(nid != TK_CLASS && nid != TK_PRIMITIVE && nid != TK_STRUCT &&
        nid != TK_ACTOR && nid != TK_TYPE)
        continue;

      if(!ast_has_annotation(node, "c_api", c->opt->strtab))
        continue;

      const char* bare_name = ast_name(ast_child(node));
      ast_t* def;
      token_id def_nid;
      ast_t* typeargs;
      ast_t* class_typeparams;

      if(!resolve_export_alias(node, nid, &def, &def_nid, &typeargs,
        &class_typeparams))
        continue;

      if(def_nid == TK_TRAIT || def_nid == TK_INTERFACE)
        continue;

      const char* def_name = ast_name(ast_child(def));
      ast_t* nominal = type_builtin_args(c->opt, def, def_name,
        typeargs);

      if(nominal == NULL)
        continue;

      reach_type_t* t = reach_type(c->reach, nominal, c->opt);

      if(t == NULL)
      {
        ast_free(nominal);
        continue;
      }

      size_t i = HASHMAP_BEGIN;
      reach_method_name_t* mn;

      while((mn = reach_method_names_next(&t->methods, &i)) != NULL)
      {
        if(mn->internal || mn->id == TK_NEW || mn->id == TK_BE)
          continue;

        if(mn->name[0] == '_')
          continue;

        size_t j = HASHMAP_BEGIN;
        reach_method_t* m;
        reach_method_t* best = NULL;

        while((m = reach_mangled_next(&mn->r_mangled, &j)) != NULL)
        {
          // A forwarding method has the signature of a supertype's method. The
          // header has the signature of the type's own method.
          if(m->internal || m->intrinsic || m->forwarding)
            continue;

          compile_method_t* c_m = (compile_method_t*)m->c_method;

          if(c_m == NULL || c_m->func == NULL)
            continue;

          if(m->cap == mn->cap)
            best = m;
          else if(best == NULL)
            best = m;
        }

        if(best == NULL)
          continue;

        if(!should_export_method(best->fun->ast, class_typeparams,
          typeargs))
          continue;

        printbuf_t* buf = printbuf_new();

        if(use_name[0] != '\0')
          printbuf(buf, "%s_%s_%s", use_name, bare_name, mn->name);
        else
          printbuf(buf, "%s_%s", bare_name, mn->name);

        sanitize_c_name(buf->m);
        const char* export_name = stringtab(c->opt->strtab, buf->m);
        printbuf_free(buf);

        if(LLVMGetNamedFunction(c->module, export_name) != NULL)
          continue;

        gen_export_wrapper(c, t, best, export_name, def_nid == TK_PRIMITIVE);
      }

      ast_free(nominal);
    }
  }
}

void gen_export_wrappers(compile_t* c, ast_t* program)
{
  for(ast_t* module = ast_child(program); module != NULL;
    module = ast_sibling(module))
  {
    for(ast_t* file = ast_child(module); file != NULL;
      file = ast_sibling(file))
    {
      for(ast_t* node = ast_child(file); node != NULL;
        node = ast_sibling(node))
      {
        if(ast_id(node) != TK_USE)
          continue;

        const char* use_name = resolve_use_name(node);

        if(use_name == NULL)
          continue;

        ast_t* used_mod = (ast_t*)ast_data(node);

        if(used_mod == NULL || ast_id(used_mod) != TK_MODULE)
          continue;

        if(!module_has_exports(used_mod, c->opt))
          continue;

        printbuf_t* prefix_buf = printbuf_new();
        printbuf(prefix_buf, "%s", use_name);
        sanitize_c_name(prefix_buf->m);

        gen_wrappers_for_exports(c, used_mod, prefix_buf->m);
        printbuf_free(prefix_buf);
      }
    }
  }

  ast_t* main_mod = ast_child(program);

  if(module_has_exports(main_mod, c->opt))
    gen_wrappers_for_exports(c, main_mod, "");
}

static void reach_exported_types(compile_t* c, ast_t* program)
{
  for(ast_t* module = ast_child(program); module != NULL;
    module = ast_sibling(module))
  {
    for(ast_t* file = ast_child(module); file != NULL;
      file = ast_sibling(file))
    {
      for(ast_t* node = ast_child(file); node != NULL;
        node = ast_sibling(node))
      {
        token_id nid = ast_id(node);

        if(nid != TK_CLASS && nid != TK_PRIMITIVE && nid != TK_STRUCT &&
          nid != TK_ACTOR && nid != TK_TYPE)
          continue;

        if(!ast_has_annotation(node, "c_api", c->opt->strtab))
          continue;

        ast_t* def;
        token_id def_nid;
        ast_t* typeargs;
        ast_t* class_typeparams;

        if(!resolve_export_alias(node, nid, &def, &def_nid, &typeargs,
          &class_typeparams))
          continue;

        if(def_nid == TK_TRAIT || def_nid == TK_INTERFACE)
          continue;

        const char* def_name = ast_name(ast_child(def));
        ast_t* nominal = type_builtin_args(c->opt, def, def_name,
          typeargs);

        if(nominal == NULL)
          continue;

        ast_t* members = ast_childidx(def, 4);

        if(ast_id(members) == TK_NONE)
        {
          ast_free(nominal);
          continue;
        }

        for(ast_t* member = ast_child(members); member != NULL;
          member = ast_sibling(member))
        {
          ast_t* fun = member;

          if(ast_id(fun) == TK_METHODGROUP)
            fun = select_export_specialization(fun, class_typeparams, typeargs,
              c->opt);

          if(ast_id(fun) == TK_FUN &&
            should_export_method(fun, class_typeparams, typeargs))
          {
            const char* method_name = ast_name(ast_childidx(fun, 1));
            reach(c->reach, nominal, method_name, NULL, c->opt);
          }
        }

        ast_free(nominal);
      }
    }
  }
}

static bool generate_by_value_thunks(compile_t* c, ast_t* program)
{
  errors_t* errors = c->opt->check.errors;
  bool any = false;
  bool ok = true;

  for(ast_t* module = ast_child(program); module != NULL;
    module = ast_sibling(module))
  {
    for(ast_t* file = ast_child(module); file != NULL;
      file = ast_sibling(file))
    {
      for(ast_t* node = ast_child(file); node != NULL;
        node = ast_sibling(node))
      {
        if(ast_id(node) != TK_USE)
          continue;

        ast_t* ffidecl = NULL;
        for(ast_t* child = ast_child(node); child != NULL;
          child = ast_sibling(child))
        {
          if(ast_id(child) == TK_FFIDECL)
          {
            ffidecl = child;
            break;
          }
        }

        if(ffidecl == NULL)
          continue;

        AST_GET_CHILDREN(ffidecl, id, ret_typeargs, params, named_params,
          can_err);

        ast_t* ret_type_ast = ast_child(ret_typeargs);
        bool ret_by_value = (ret_type_ast != NULL) &&
          ast_has_annotation(ret_type_ast, "by_value", c->opt->strtab);

        size_t param_count = ast_childcount(params);
        bool has_any_by_value = ret_by_value;

        if(!has_any_by_value)
        {
          ast_t* param = ast_child(params);
          for(size_t i = 0; i < param_count; i++)
          {
            if(ast_has_annotation(param, "by_value", c->opt->strtab))
            {
              has_any_by_value = true;
              break;
            }
            param = ast_sibling(param);
          }
        }

        if(!has_any_by_value)
          continue;

        any = true;

        const char* f_name = ast_name(id) + 1;

        // TK_STRING names allow arbitrary text, which would inject C code
        // into the generated thunk source.
        bool valid_c_id = (f_name[0] != '\0') &&
          (f_name[0] == '_' || (f_name[0] >= 'A' && f_name[0] <= 'Z') ||
           (f_name[0] >= 'a' && f_name[0] <= 'z'));

        for(const char* ch = f_name + 1; valid_c_id && *ch != '\0'; ch++)
        {
          if(*ch != '_' && !(*ch >= 'A' && *ch <= 'Z') &&
            !(*ch >= 'a' && *ch <= 'z') && !(*ch >= '0' && *ch <= '9'))
          {
            valid_c_id = false;
          }
        }

        if(!valid_c_id)
        {
          ast_error(errors, id,
            "FFI name '%s' is not a valid C identifier and cannot be "
            "used with \\by_value\\", f_name);
          ok = false;
          continue;
        }

        // LLVMLinkModules2 rejects duplicate symbol definitions.
        printbuf_t* dedup_buf = printbuf_new();
        printbuf(dedup_buf, "__pony_thunk_%s", f_name);
        bool already_linked =
          LLVMGetNamedFunction(c->module, dedup_buf->m) != NULL;
        printbuf_free(dedup_buf);

        if(already_linked)
          continue;

        reach_type_t* ret_type = NULL;
        bool ret_is_struct = false;

        if(ret_type_ast != NULL)
          ret_type = reach_type(c->reach, ret_type_ast, c->opt);

        if(ret_type == NULL)
          continue;

        if(ret_by_value)
        {
          if(is_pointer(ret_type->ast) || is_nullable_pointer(ret_type->ast))
          {
            ast_error(errors, ffidecl,
              "Pointer/NullablePointer is already passed by reference and "
              "cannot be used with \\by_value\\ FFI '%s'", f_name);
            ok = false;
            continue;
          }

          if(ret_type->underlying != TK_STRUCT)
          {
            ast_error(errors, ffidecl,
              "\\by_value\\ on return type of '%s' requires a struct type",
              f_name);
            ok = false;
            continue;
          }

          ret_is_struct = true;
        }

        reach_type_t** param_types = NULL;
        bool* param_by_value = NULL;
        size_t alloc_count = param_count;

        if(param_count > 0)
        {
          param_types = (reach_type_t**)ponyint_pool_alloc_size(
            alloc_count * sizeof(reach_type_t*));
          param_by_value = (bool*)ponyint_pool_alloc_size(
            alloc_count * sizeof(bool));

          ast_t* param = ast_child(params);
          bool params_ok = true;
          bool params_unreachable = false;

          for(size_t i = 0; i < param_count; i++)
          {
            param_by_value[i] = ast_has_annotation(param, "by_value",
              c->opt->strtab);

            if(ast_id(param) == TK_ELLIPSIS)
            {
              ast_error(errors, param,
                "\\by_value\\ is not compatible with variadic FFI "
                "declarations");
              params_ok = false;
              break;
            }

            ast_t* p_type = ast_childidx(param, 1);

            if(p_type == NULL || ast_id(p_type) != TK_NOMINAL)
            {
              ast_error(errors, param,
                "cannot resolve parameter type for \\by_value\\ FFI '%s'",
                f_name);
              params_ok = false;
              break;
            }

            param_types[i] = reach_type(c->reach, p_type, c->opt);

            if(param_types[i] == NULL)
            {
              params_unreachable = true;
              break;
            }

            if(param_by_value[i])
            {
              if(is_pointer(param_types[i]->ast) ||
                is_nullable_pointer(param_types[i]->ast))
              {
                ast_error(errors, param,
                  "Pointer/NullablePointer is already passed by reference "
                  "and cannot be used with \\by_value\\ FFI '%s'", f_name);
                params_ok = false;
                break;
              }

              if(param_types[i]->underlying != TK_STRUCT)
              {
                ast_error(errors, param,
                  "\\by_value\\ on parameter of '%s' requires a struct type",
                  f_name);
                params_ok = false;
                break;
              }
            }

            param = ast_sibling(param);
          }

          if(params_unreachable)
          {
            ponyint_pool_free_size(
              alloc_count * sizeof(reach_type_t*), param_types);
            ponyint_pool_free_size(
              alloc_count * sizeof(bool), param_by_value);
            continue;
          }

          if(!params_ok)
          {
            ponyint_pool_free_size(
              alloc_count * sizeof(reach_type_t*), param_types);
            ponyint_pool_free_size(
              alloc_count * sizeof(bool), param_by_value);
            ok = false;
            continue;
          }
        }

        printbuf_t* src_buf = printbuf_new();

        if(!generate_thunk_source(src_buf, f_name, param_types,
          param_by_value, param_count, ret_type, ret_is_struct, errors,
          c->opt->strtab))
        {
          printbuf_free(src_buf);
          if(param_types != NULL)
            ponyint_pool_free_size(
              alloc_count * sizeof(reach_type_t*), param_types);
          if(param_by_value != NULL)
            ponyint_pool_free_size(
              alloc_count * sizeof(bool), param_by_value);
          ok = false;
          continue;
        }

        if(c->opt->verbosity >= VERBOSITY_INFO)
          fprintf(stderr, " FFI thunk for %s\n", f_name);

        LLVMModuleRef thunk_mod = compile_ffi_thunk(c, c->opt, src_buf->m);
        printbuf_free(src_buf);

        if(param_types != NULL)
          ponyint_pool_free_size(
            alloc_count * sizeof(reach_type_t*), param_types);
        if(param_by_value != NULL)
          ponyint_pool_free_size(
            alloc_count * sizeof(bool), param_by_value);

        if(thunk_mod == NULL)
        {
          ast_error(errors, ffidecl,
            "failed to compile FFI thunk for '%s'", f_name);
          ok = false;
          continue;
        }

        if(LLVMLinkModules2(c->module, thunk_mod))
        {
          ast_error(errors, ffidecl,
            "failed to merge FFI thunk module for '%s'", f_name);
          ok = false;
          continue;
        }
      }
    }
  }

  if(any && c->opt->verbosity >= VERBOSITY_MINIMAL)
    fprintf(stderr, "Generated FFI by-value thunks\n");

  return ok;
}


// Build the program lib paths once and keep them in c->lib_paths.
static void build_link_paths(compile_t* c, ast_t* program)
{
  program_lib_build_args_embedded(program, c->opt);

  size_t count = program_lib_path_count(program);
  c->lib_path_count = count;
  c->lib_paths = NULL;

  if(count == 0)
    return;

  const char** dirs = (const char**)ponyint_pool_alloc_size(
    count * sizeof(const char*));

  for(size_t i = 0; i < count; i++)
    dirs[i] = program_lib_path_at(program, i);

  c->lib_paths = dirs;
}

bool genexe(compile_t* c, ast_t* program)
{
  errors_t* errors = c->opt->check.errors;

  // The first module is the main module. It has to have a Main actor.
  const char* main_actor = c->str_Main;
  const char* env_class = c->str_Env;
  const char* module_name = c->filename;

  if((c->opt->bin_name != NULL) && (strlen(c->opt->bin_name) > 0))
    c->filename = c->opt->bin_name;

  ast_t* module = ast_child(program);
  ast_t* main_def = ast_get(module, main_actor, NULL);

  if(main_def == NULL)
  {
    errorf(errors, NULL, "no Main actor found in module '%s'", module_name);
    return false;
  }

  // Generate the Main actor and the Env class.
  ast_t* main_ast = type_builtin(c->opt, main_def, main_actor);
  ast_t* env_ast = type_builtin(c->opt, main_def, env_class);

  deferred_reification_t* main_create = lookup(c->opt, main_ast, main_ast,
    c->str_create);

  if(main_create == NULL)
  {
    ast_free(main_ast);
    ast_free(env_ast);
    return false;
  }

  deferred_reify_free(main_create);

  if(c->opt->verbosity >= VERBOSITY_INFO)
    fprintf(stderr, " Reachability\n");
  reach(c->reach, main_ast, c->str_create, NULL, c->opt);
  reach(c->reach, main_ast, stringtab(c->opt->strtab, "runtime_override_defaults"), NULL, c->opt);
  reach(c->reach, env_ast, c->str__create, NULL, c->opt);

  reach_exported_types(c, program);
  reach_finish(c->reach, c->opt);

  // reach() can't signal failure through its void return. If it aborted on an
  // over-large generic instantiation it left stub types behind and already
  // reported the error, so fail now — before painting/codegen, which would
  // touch those stubs. The same applies when reachability emits errors (e.g. a
  // method lookup failed on a union type).
  if(reach_limit_exceeded(c->reach) ||
    errors_get_count(c->opt->check.errors) > 0)
  {
    ast_free(main_ast);
    ast_free(env_ast);
    return false;
  }

  if(c->opt->limit == PASS_REACH)
  {
    ast_free(main_ast);
    ast_free(env_ast);
    return true;
  }

  if(c->opt->verbosity >= VERBOSITY_INFO)
    fprintf(stderr, " Selector painting\n");
  pass_timers_start(c->opt->timers, PASS_TIMERS_PROGRAM_MOD, pass_name(PASS_PAINT));
  paint(&c->reach->types);
  pass_timers_stop(c->opt->timers, PASS_TIMERS_PROGRAM_MOD, pass_name(PASS_PAINT));

  plugin_visit_reach(c->reach, c->opt, true);

  if(c->opt->limit == PASS_PAINT)
  {
    ast_free(main_ast);
    ast_free(env_ast);
    return true;
  }

  if(!generate_by_value_thunks(c, program))
  {
    ast_free(main_ast);
    ast_free(env_ast);
    return false;
  }

  if(c->opt->mutate)
  {
    if(!mutate_check_scopes(c->opt, program))
    {
      ast_free(main_ast);
      ast_free(env_ast);
      return false;
    }

    mutate_init(&c->mutate);
    c->mutant_selector = mutate_declare_selector(c);
    c->mutate_enabled = mutate_declare_enabled(c);
    c->coverage_counters = mutate_declare_coverage(c);
  }

  if(!gentypes(c))
  {
    ast_free(main_ast);
    ast_free(env_ast);
    return false;
  }

  gen_export_wrappers(c, program);

  if(c->opt->verbosity >= VERBOSITY_ALL)
    reach_dump(c->reach);

  reach_type_t* t_main = reach_type(c->reach, main_ast, c->opt);
  reach_type_t* t_env = reach_type(c->reach, env_ast, c->opt);

  ast_free(main_ast);
  ast_free(env_ast);

  if((t_main == NULL) || (t_env == NULL))
    return false;

  gen_main(c, t_main, t_env);

  plugin_visit_compile(c, c->opt);

  if(!pony_specific_opt(c))
    return false;

  // codegen_merge_runtime_bitcode reads c->lib_paths, so build them
  // first.
  build_link_paths(c, program);

  if(!codegen_merge_runtime_bitcode(c))
    return false;

  codegen_stamp_target_attrs(c);

  if(c->opt->limit == PASS_LLVM_IR)
  {
    const char* file_o = genobj(c);
    return file_o != NULL;
  }

  const char** bc_files = NULL;
  size_t bc_count = 0;

  if(!split_and_emit_bitcode(c, &bc_files, &bc_count))
    return false;

  if(c->opt->limit == PASS_BITCODE)
  {
    ponyint_pool_free_size(bc_count * sizeof(const char*), (void*)bc_files);
    return true;
  }

  codegen_dispose_modules(c);
  codegen_dispose_context(c);

#if defined(__GLIBC__)
  // glibc does not return most freed memory to the operating system on its
  // own. Return it before linking: a compiler that runs the link itself waits
  // while the linker runs as a separate process, and memory glibc still holds
  // counts against the machine during that time. A compiler that hands the
  // link off exits before it runs, which returns everything.
  if(!c->opt->defer_link)
    malloc_trim(0);
#endif

  link_inputs_t inputs;
  inputs.bc_files = bc_files;
  inputs.bc_count = bc_count;
  inputs.program = program;

#ifdef PLATFORM_IS_POSIX_BASED
  std::string mutate_final;
  std::string mutate_tmp;

  if(c->opt->mutate)
  {
    size_t len = mutate_info_path(NULL, 0, c->opt->output, c->filename);
    mutate_final.resize(len + 1);
    mutate_info_path(&mutate_final[0], len + 1, c->opt->output, c->filename);
    mutate_final.resize(len);
    mutate_tmp = mutate_final + ".tmp";

    int err = mutate_write_info_to(&c->mutate, mutate_tmp.c_str(),
      c->filename);

    if(err != 0)
    {
      if(err > 0)
        errorf(errors, NULL, "couldn't write mutation info file %s: %s",
          mutate_tmp.c_str(), strerror(err));
      else
        errorf(errors, NULL, "couldn't write mutation info file %s",
          mutate_tmp.c_str());

      unlink(mutate_tmp.c_str());
      cleanup_bc_files(bc_files, bc_count);
      return false;
    }

    inputs.mutate_tmp = mutate_tmp.c_str();
    inputs.mutate_final = mutate_final.c_str();
  }

  if(!link_exe(c, &inputs))
  {
    // ponylink or run_link may have removed these already; a link that
    // failed before run_link built its job leaves them here. The LTO object
    // directory exists only once lld has run, and run_link's job names it.
    if(inputs.mutate_tmp != NULL)
      unlink(inputs.mutate_tmp);

    cleanup_bc_files(bc_files, bc_count);
    return false;
  }

  // The files are ponylink's to remove; only the list is the compiler's.
  ponyint_pool_free_size(bc_count * sizeof(const char*), (void*)bc_files);
  return true;
#else
  if(!link_exe(c, &inputs))
  {
    cleanup_bc_files(bc_files, bc_count);
    return false;
  }

  if(c->opt->mutate)
  {
    int err = mutate_write_info(&c->mutate, c->opt->output, c->filename);

    if(err != 0)
    {
      if(err > 0)
        errorf(errors, NULL, "couldn't write mutation info file: %s",
          strerror(err));
      else
        errorf(errors, NULL, "couldn't write mutation info file");
      return false;
    }
  }

  // Shim objects are removed here, after a successful PASS_ALL link.
  // Under --pass levels below PASS_ALL they persist, and a failed link
  // leaves them too.
  size_t c_object_count = program_c_object_count(program);

  for(size_t i = 0; i < c_object_count; i++)
    _unlink(program_c_object_at(program, i));

  cleanup_bc_files(bc_files, bc_count);

  return true;
#endif
}

link_job_t* ponyc_take_pending_link(pass_opt_t* options)
{
  link_job_t* job = options->pending_link;
  options->pending_link = NULL;
  return job;
}

#ifdef PLATFORM_IS_POSIX_BASED
bool ponyc_write_link_job(link_job_t* job, int fd)
{
  std::string data;

  for(const char* arg : pony_link_job_argv(job->ponylink, job->options))
  {
    if(arg == NULL)
      break;

    data += arg;
    data.push_back('\0');
  }

  data += PONYC_JOB_END;
  data.push_back('\0');

  // A reader that has gone away must fail the write with EPIPE rather than
  // kill the compiler, which still has the job's files to remove.
  struct sigaction ignore;
  struct sigaction old_action;
  memset(&ignore, 0, sizeof(ignore));
  ignore.sa_handler = SIG_IGN;
  sigemptyset(&ignore.sa_mask);
  sigaction(SIGPIPE, &ignore, &old_action);

  size_t written = 0;
  bool ok = true;

  while(written < data.size())
  {
    ssize_t n = write(fd, data.data() + written, data.size() - written);

    if(n < 0)
    {
      if(errno == EINTR)
        continue;

      ok = false;
      break;
    }

    written += (size_t)n;
  }

  int write_errno = errno;
  sigaction(SIGPIPE, &old_action, NULL);

  if(ok)
  {
    delete job;
    return true;
  }

  ponyc_abandon_link(job);
  errno = write_errno;
  return false;
}
#endif

void ponyc_abandon_link(link_job_t* job)
{
  if(job == NULL)
    return;

#ifdef PLATFORM_IS_POSIX_BASED
  pony_link_remove_temporaries(job->options);
#endif
  delete job;
}
