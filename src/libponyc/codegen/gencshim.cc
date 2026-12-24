#include "gencshim.h"
#include "codegen.h"
#include "genopt.h"
#include "genexe.h"
#include "../pkg/package.h"
#include "../pkg/program.h"
#include "../ast/error.h"
#include "../ast/printbuf.h"
#include "../ast/stringtab.h"
#include "../reach/reach.h"
#include "../type/subtype.h"
#include "paths.h"
#include "ponyassert.h"

#ifdef _MSC_VER
#  pragma warning(push)
// 4003/4244/4267/4624/4141/4146 are the standard noisy-diagnostic suppressions
// for pulling LLVM/clang headers in under MSVC, carried as a set from the
// existing LLVM-include pattern.
#  pragma warning(disable:4003)
#  pragma warning(disable:4244)
#  pragma warning(disable:4267)
#  pragma warning(disable:4624)
#  pragma warning(disable:4141)
#  pragma warning(disable:4146)
// 4805 is the one addition beyond that inherited set: clang's own headers
// (TemplateName.h, TypeBase.h) mix bool into | expressions.
#  pragma warning(disable:4805)
#endif

#include <clang/AST/ASTConsumer.h>
#include <clang/AST/ASTContext.h>
#include <clang/AST/Attr.h>
#include <clang/AST/Decl.h>
#include <clang/AST/Mangle.h>
#include <clang/Basic/Diagnostic.h>
#include <clang/Basic/FileManager.h>
#include <clang/Basic/Linkage.h>
#include <clang/Basic/SourceManager.h>
#include <clang/Basic/TargetInfo.h>
#include <clang/Basic/Version.h>
#include <clang/CodeGen/CodeGenAction.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/CompilerInvocation.h>
#include <clang/Frontend/MultiplexConsumer.h>
#include <clang/Lex/PreprocessorOptions.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallString.h>
#include <llvm/ADT/StringMap.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/CrashRecoveryContext.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/Path.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/TargetParser/Triple.h>

#ifdef _MSC_VER
#  pragma warning(pop)
#endif

#include <stdio.h>
#include <string.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <sys/stat.h>

#  define PATH_SLASH '/'


static bool dir_exists(const char* path)
{
  struct stat st;
  return (stat(path, &st) == 0) && S_ISDIR(st.st_mode);
}


// Routes clang diagnostics into ponyc's error collection. Errors and fatals
// become ponyc errors (with the C file and line:column in the message);
// warnings go to stderr so they're visible without failing the build; notes
// follow whichever diagnostic they elaborate on, mirroring clang's own
// presentation.
class PonyDiagConsumer : public clang::DiagnosticConsumer
{
public:
  explicit PonyDiagConsumer(errors_t* errors)
    : errors_(errors), prev_(SINK_NONE)
  {}

  void HandleDiagnostic(clang::DiagnosticsEngine::Level level,
    const clang::Diagnostic& info) override
  {
    // Keep the base class' error/warning counts current.
    clang::DiagnosticConsumer::HandleDiagnostic(level, info);

    llvm::SmallString<256> text;
    info.FormatDiagnostic(text);

    const char* file = NULL;
    unsigned line = 0;
    unsigned col = 0;

    if(info.hasSourceManager() && info.getLocation().isValid())
    {
      const clang::SourceManager& sm = info.getSourceManager();
      clang::PresumedLoc ploc = sm.getPresumedLoc(info.getLocation());

      if(ploc.isValid())
      {
        file = ploc.getFilename();
        line = ploc.getLine();
        col = ploc.getColumn();
      }
    }

    switch(level)
    {
      case clang::DiagnosticsEngine::Error:
      case clang::DiagnosticsEngine::Fatal:
        // errorf_at carries the location in errormsg_t's fields, so shim
        // errors print as "file:line:pos: msg" exactly like native ponyc
        // errors and stay machine-parseable (editors, CI annotators).
        if(file != NULL)
          errorf_at(errors_, file, line, col, "%s", text.c_str());
        else
          errorf(errors_, NULL, "%s", text.c_str());

        prev_ = SINK_ERROR;
        break;

      case clang::DiagnosticsEngine::Note:
        // Notes elaborate on the diagnostic immediately before them, so
        // they follow it to its sink: an error's notes join its error
        // frame, anything else's (a warning's, or the rare note with no
        // preceding diagnostic) go to stderr. prev_ deliberately stays
        // unchanged here: a chain of notes after one diagnostic all belong
        // to it.
        if(prev_ == SINK_ERROR)
        {
          if(file != NULL)
            errorf_at_continue(errors_, file, line, col, "%s",
              text.c_str());
          else
            errorf_continue(errors_, NULL, "%s", text.c_str());
        }
        else
        {
          if(file != NULL)
            fprintf(stderr, "%s:%u:%u: note: %s\n", file, line, col,
              text.c_str());
          else
            fprintf(stderr, "note: %s\n", text.c_str());
        }
        break;

      default:
        if(file != NULL)
          fprintf(stderr, "%s:%u:%u: warning: %s\n", file, line, col,
            text.c_str());
        else
          fprintf(stderr, "warning: %s\n", text.c_str());

        prev_ = SINK_WARNING;
        break;
    }
  }

private:
  enum sink_t
  {
    SINK_NONE,
    SINK_ERROR,
    SINK_WARNING
  };

  errors_t* errors_;
  sink_t prev_;
};


// Locate clang's resource directory (builtin headers such as stddef.h).
// It ships at a known offset from the ponyc binary: ../lib/clang/<major>
// in an installation (see the CMake install rules), or
// ../libs/lib/clang/<major> when running from a build tree.
static const char* clang_resource_dir(pass_opt_t* opt, errors_t* errors)
{
  char exec_dir[FILENAME_MAX];

  if(!get_compiler_exe_directory(exec_dir, opt->argv0))
  {
    errorf(errors, NULL, "unable to determine ponyc's own path while "
      "looking for clang's resource directory");
    return NULL;
  }

  char buf[FILENAME_MAX];

  // Installed layout: <ponydir>/bin/ponyc + <ponydir>/lib/clang/<major>.
  if(pony_snprintf_fits(snprintf(buf, sizeof(buf), "%s..%clib%cclang%c%d",
    exec_dir, PATH_SLASH, PATH_SLASH, PATH_SLASH, CLANG_VERSION_MAJOR),
    sizeof(buf)) && dir_exists(buf))
    return stringtab(opt->strtab, buf);

  // Build tree: build/<config>/ponyc + build/libs/lib/clang/<major>.
  if(pony_snprintf_fits(snprintf(buf, sizeof(buf),
    "%s..%clibs%clib%cclang%c%d", exec_dir, PATH_SLASH, PATH_SLASH,
    PATH_SLASH, PATH_SLASH, CLANG_VERSION_MAJOR), sizeof(buf)) &&
    dir_exists(buf))
    return stringtab(opt->strtab, buf);

  if(pony_snprintf_fits(snprintf(buf, sizeof(buf),
    "%s..%clibs%clib64%cclang%c%d", exec_dir, PATH_SLASH, PATH_SLASH,
    PATH_SLASH, PATH_SLASH, CLANG_VERSION_MAJOR), sizeof(buf)) &&
    dir_exists(buf))
    return stringtab(opt->strtab, buf);

  errorf(errors, NULL, "unable to find clang's resource directory "
    "(lib/clang/%d) next to the ponyc installation; C shims need its "
    "builtin headers", CLANG_VERSION_MAJOR);
  return NULL;
}


// The sysroot the shim compile resolves system headers against. Shares the
// meaning of the link-side sysroot (genexe.cc resolve_sysroot): --sysroot
// when given, the host root for native builds. A macOS target, on any
// host, takes its headers from macos_sdk_root, as its link does, and never
// uses a cross-toolchain sysroot. A cross build without
// --sysroot probes the cross-toolchain locations the link side probes.
static const char* c_shim_sysroot(pass_opt_t* opt, errors_t* errors)
{
  if(opt->sysroot != NULL && opt->sysroot[0] != '\0')
    return stringtab(opt->strtab, opt->sysroot);

  if(!is_cross_compiling(opt) || target_is_macosx(opt->triple))
    return "";

#ifdef PLATFORM_IS_POSIX_BASED
  // A Windows target's headers come from the Win32 registry / vswhere, which
  // exist only on a Windows host; --sysroot can't substitute. Give the
  // host-requirement error directly rather than the generic sysroot one that
  // would send the user down a path that can't work. (Cross-compiling shims
  // to/from Windows isn't supported yet; this is just a clear diagnostic for
  // anyone who tries. The same message backstops the with-sysroot case in
  // add_system_include_args.)
  if(target_is_windows(opt->triple))
  {
    errorf(errors, NULL, "compiling C shims for a Windows target is only "
      "supported from a Windows host");
    return NULL;
  }

  // Otherwise this is an ELF cross build with no --sysroot: resolve the
  // sysroot exactly the way the linker does, via the shared
  // find_cross_toolchain_sysroot. So a cross build that links without
  // --sysroot also compiles its shims without one, and the two can't drift.
  return find_cross_toolchain_sysroot(opt, errors);
#else
  // Cross-compiling shims from a Windows host: the POSIX cross-toolchain
  // probe doesn't exist here, and cross-from-Windows isn't link-supported
  // anyway.
  errorf(errors, NULL,
    "cross-compiling C shims for %s requires --sysroot=<path>", opt->triple);
  return NULL;
#endif
}


// Returns true when the directory exists and was pushed.
static bool push_isystem(pass_opt_t* opt, std::vector<const char*>& args,
  errors_t* errors, const char* flag, const char* sysroot,
  const char* suffix)
{
  char buf[FILENAME_MAX];
  int written = snprintf(buf, sizeof(buf), "%s%s", sysroot, suffix);

  if((written < 0) || ((size_t)written >= sizeof(buf)))
  {
    // Without this, a too-long sysroot would silently skip the directory
    // and surface later as a confusing header-not-found in the shim.
    errorf(errors, NULL, "system include path '%s%s' is too long", sysroot,
      suffix);
    return false;
  }

  if(!dir_exists(buf))
    return false;

  args.push_back(flag);
  args.push_back(stringtab(opt->strtab, buf));
  return true;
}


// System include directories for the target, derived from the same sysroot
// the embedded linker uses — hand-rolled like LLD rather than driven through
// clang's Driver, so the headers the shim compiles against stay consistent
// with the libc the link resolves against (see #5468, decision 1). The
// order mirrors what clang's driver emits for these targets: /usr/local,
// the multiarch directory, then the libc include root. Directories that
// don't exist are skipped.
static bool add_system_include_args(pass_opt_t* opt, const char* sysroot,
  std::vector<const char*>& args, errors_t* errors)
{
  if(target_is_macosx(opt->triple))
  {
#ifdef PLATFORM_IS_WINDOWS
    // The SDK discovery below is POSIX (popen/xcrun); rather than silently
    // compiling with no system headers, say so.
    errorf(errors, NULL, "compiling C shims for a macOS target is not "
      "supported from a Windows host");
    return false;
#else
    const char* sdk_root = macos_sdk_root(opt, errors);

    if(sdk_root == NULL)
      return false;

    if(push_isystem(opt, args, errors, "-internal-isystem", sdk_root,
      "/usr/include"))
      return true;

    errorf(errors, NULL, "macOS SDK '%s' has no usr/include directory",
      sdk_root);
    return false;
#endif
  }

  if(target_is_windows(opt->triple))
  {
#ifdef PLATFORM_IS_WINDOWS
    // The compile-side mirror of the vcvars lib-dir discovery the COFF linker
    // uses (genexe.cc): the same MSVC + Windows SDK toolchain, so a shim
    // compiles against the headers whose libs the link resolves. The include
    // dirs are siblings of the lib dirs vcvars finds.
    vcvars_t vcvars;
    memset(&vcvars, 0, sizeof(vcvars));

    if(!vcvars_get(opt, &vcvars, errors))
      return false;

    // MS-compatibility cc1 flags the driver injects for an MSVC target and
    // cc1 does NOT infer from the triple. Without these a shim compiles with
    // _MSC_VER undefined and MS extensions off, and the SDK/UCRT headers
    // below won't parse. -fms-compatibility-version sets _MSC_VER; cc1 leaves
    // it 0 (no _MSC_VER) when the flag is absent — unlike the driver, it
    // supplies no default — so we must pass a version. Use the toolchain's own
    // cl.exe version (vcvars) so it matches; fall back to 19.33 (clang's own
    // driver default when it can't read cl.exe) if the read failed.
    const char* msc_ver = (vcvars.msvc_version[0] != '\0')
      ? vcvars.msvc_version : "19.33";
    char verbuf[64];
    snprintf(verbuf, sizeof(verbuf), "-fms-compatibility-version=%s", msc_ver);

    args.push_back("-fms-extensions");
    args.push_back("-fms-compatibility");
    args.push_back(stringtab(opt->strtab, verbuf));

    if(target_is_x86(opt->triple))
      args.push_back("-fms-volatile");

    // clang's MSVC system-include order (Driver/ToolChains/MSVC.cpp): the
    // MSVC headers, then the SDK's ucrt, shared, um. All -internal-isystem;
    // unlike the Unix libc dirs, clang does not wrap these in extern "C".
    // Each is dir_exists-guarded (push_isystem), so a partial toolchain
    // degrades to a clear header-not-found instead of a silent miss.
    bool any = false;
    any |= push_isystem(opt, args, errors, "-internal-isystem",
      vcvars.msvc_include, "");
    any |= push_isystem(opt, args, errors, "-internal-isystem",
      vcvars.ucrt_include, "");
    any |= push_isystem(opt, args, errors, "-internal-isystem",
      vcvars.shared_include, "");
    any |= push_isystem(opt, args, errors, "-internal-isystem",
      vcvars.um_include, "");

    if(!any)
    {
      errorf(errors, NULL, "found an MSVC toolchain but none of its C include "
        "directories exist; cannot compile C shims");
      return false;
    }

    return true;
#else
    // Discovery needs the Win32 registry / vswhere, so a Windows target can
    // only get its headers from a Windows host. Say so rather than compiling
    // with no system headers.
    errorf(errors, NULL, "compiling C shims for a Windows target is only "
      "supported from a Windows host");
    return false;
#endif
  }

  // Linux and the BSDs share the classic layout; the order and the
  // directory set mirror what the clang driver emits for these targets
  // (including <sysroot>/include, which musl-style sysroots use). The
  // -internal-externc-isystem variant the driver uses for these dirs only
  // affects implicit extern "C" wrapping in C++ compiles; shims are compiled
  // -x c, where it is inert — kept here for byte-parity with the driver.
  bool any = false;

  // Nix system headers live under /nix/store, not FHS paths, so the
  // Nix include dirs must precede the FHS probes.
  {
    nixenv_t nix;
    if(nixenv_probe_target(opt, &nix))
    {
      for(size_t i = 0; i < nix.include_dir_count; i++)
      {
        any |= push_isystem(opt, args, errors, "-internal-isystem",
          nix.include_dirs[i], "");
      }
    }
  }

  any |= push_isystem(opt, args, errors, "-internal-isystem", sysroot,
    "/usr/local/include");

  char multiarch[FILENAME_MAX];
  int written = snprintf(multiarch, sizeof(multiarch), "/usr/include/%s",
    system_triple(opt));

  if((written >= 0) && ((size_t)written < sizeof(multiarch)))
    any |= push_isystem(opt, args, errors, "-internal-externc-isystem",
      sysroot, multiarch);

  any |= push_isystem(opt, args, errors, "-internal-externc-isystem",
    sysroot, "/include");

  any |= push_isystem(opt, args, errors, "-internal-externc-isystem",
    sysroot, "/usr/include");

  // Per-directory skipping is right (multiarch and /usr/local are
  // legitimately absent on many systems), but an explicit --sysroot that
  // yields nothing at all deserves a direct answer, like the macOS branch
  // gives, instead of header-not-found errors from the shim.
  if(!any && (sysroot[0] != '\0'))
  {
    errorf(errors, NULL, "sysroot '%s' has no usable include directories\n"
      "  Searched: usr/local/include, usr/include/<triple>, include, "
      "usr/include", sysroot);
    return false;
  }

  if(!any)
  {
    struct stat nixos_st;
    if(stat("/etc/NIXOS", &nixos_st) == 0)
    {
      if(getenv("NIX_CC") == NULL)
        errorf(errors, NULL,
          "no system include directories found.\n"
          "  On NixOS, run ponyc inside nix-shell or nix develop"
          " so that NIX_CC, NIX_LDFLAGS, and NIX_CFLAGS_COMPILE are set.");
      else
        errorf(errors, NULL,
          "no system include directories found.\n"
          "  NIX_CC is set but NIX_CFLAGS_COMPILE appears missing or empty."
          " Check your Nix shell derivation.");
      return false;
    }
  }

  return true;
}


// ponyc's own runtime headers are on every shim's include path: calling
// runtime APIs (pony.h) and pony_assert (ponyassert.h) is a core shim use
// case, and without this users hard-code their installation path in
// cincludedir: ("/home/me/.local/ponyup/ponyc-.../include"), which breaks on
// every toolchain update.
//
// Installed layout: <ponydir>/include/pony holds the headers a shim names
// directly (pony.h, ponyassert.h, platform.h, threads.h, paths.h), with
// pony/detail/atomics.h under <ponydir>/include/pony/detail. So
// "#include <pony.h>" resolves against ../include/pony, while pony.h's own
// "#include <pony/detail/atomics.h>" resolves against ../include. Both offsets
// are needed (the order between these two doesn't change resolution — no shim
// header is reachable from both roots). Headers live under pony/ so that when
// the install dir is a shared system include (DESTDIR packaging, Windows), no
// flat collision-prone name (paths.h, threads.h) lands there.
//
// Load-bearing ordering: these dirs are pushed AFTER the system include dirs
// (add_system_include_args runs before this), so a shim's direct
// "#include <threads.h>" / "#include <paths.h>" still resolves to the system
// header, not the copy under pony/. Pushing ponyc's dirs ahead of the system
// dirs would reintroduce the #5613 shadowing for shims.
//
// Build tree: the headers live in the source tree, split between
// src/libponyrt (pony.h) and src/common (ponyassert.h + pony/detail/atomics.h);
// those offsets are unchanged. Directories that don't exist are skipped, so a
// layout without the headers degrades to a clear pony.h-not-found error, and
// only for shims that include it.
static void add_pony_include_args(pass_opt_t* opt,
  std::vector<const char*>& args, errors_t* errors)
{
  char exec_dir[FILENAME_MAX];

  // clang_resource_dir already failed the build if the exe path can't be
  // determined; this is unreachable in practice.
  if(!get_compiler_exe_directory(exec_dir, opt->argv0))
    return;

  push_isystem(opt, args, errors, "-internal-isystem", exec_dir,
    "../include/pony");
  push_isystem(opt, args, errors, "-internal-isystem", exec_dir,
    "../include");
  push_isystem(opt, args, errors, "-internal-isystem", exec_dir,
    "../../src/libponyrt");
  push_isystem(opt, args, errors, "-internal-isystem", exec_dir,
    "../../src/common");
}


// Reports an error if a C file includes a header from its package's `.c_api`
// directory and a call to a method in it could run something else. That's the
// case if the file has another declaration of the function, or something
// private to the file with the method's symbol. For the program's own export.h,
// another declaration is only an error if that function is private to the file.
class ExportClashConsumer : public clang::ASTConsumer
{
public:
  ExportClashConsumer(const char* dir, bool is_program)
    : context_(NULL), dir_(dir), is_program_(is_program)
  {}

  void HandleTranslationUnit(clang::ASTContext& context) override
  {
    context_ = &context;
    names_.reset(new clang::ASTNameGenerator(context));
    own_ = generated_file("export.h");
    check_names(context.getTranslationUnitDecl());

    for(clang::NamedDecl* decl : private_)
      check_symbol(decl);
  }

private:
  // This doesn't look at expressions. They can be nested so deeply that a
  // recursive walk overflows the stack.
  void check_names(clang::DeclContext* parent)
  {
    for(clang::Decl* decl : parent->decls())
    {
      clang::FunctionDecl* fun = llvm::dyn_cast<clang::FunctionDecl>(decl);
      clang::VarDecl* var = llvm::dyn_cast<clang::VarDecl>(decl);

      if(fun != NULL)
      {
        if(seen_.insert(fun->getCanonicalDecl()).second && !check_name(fun) &&
          is_private(fun))
          private_.push_back(fun);
      } else if((var != NULL) && has_symbol(var)) {
        if(seen_.insert(var->getCanonicalDecl()).second && is_private(var))
          private_.push_back(var);
      }

      // The body of a function or a block can have declarations too.
      clang::DeclContext* child = llvm::dyn_cast<clang::DeclContext>(decl);

      if(child != NULL)
        check_names(child);
    }
  }

  // Returns true if it reported an error.
  bool check_name(clang::FunctionDecl* fun)
  {
    clang::FunctionDecl* method = NULL;
    clang::FunctionDecl* other = NULL;

    for(clang::FunctionDecl* redecl : fun->redecls())
    {
      // Clang adds an implicit declaration at a call to an undeclared function.
      // There's no second declaration to remove.
      if(redecl->isImplicit())
        continue;

      if(is_generated(redecl))
        method = redecl;
      else if((other == NULL) || source().isBeforeInTranslationUnit(
        redecl->getLocation(), other->getLocation()))
        other = redecl;
    }

    if(method == NULL)
      return false;

    // In the program's own export.h, a method's symbol is its name in C, so C
    // code can have its own declaration of it. A function that's private to the
    // file is never the method.
    bool is_own = own_ && (*file_of(method) == *own_);
    bool is_named_in_c = is_own && is_program_;

    // If the C file gives such a method another symbol, calls run the function
    // with that symbol.
    std::string symbol = symbol_of(method);

    if(!is_named_in_c || (symbol ==
      context_->getTargetInfo().getUserLabelPrefix() + method->getName().str()))
      methods_.try_emplace(symbol, method);

    if((other == NULL) || (is_named_in_c && !is_private(other)))
      return false;

    report_name(method, other, is_own);
    return true;
  }

  // If the method is from the program's package, its symbol is a name that C
  // code can use too. Something private to the file can then have the method's
  // symbol, although their names in C differ.
  void check_symbol(clang::NamedDecl* other)
  {
    clang::FunctionDecl* method = methods_.lookup(symbol_of(other));

    if(method == NULL)
      return;

    report(other, "'%0' has the same symbol as a \\c_api\\ method, so a call "
      "to the method in %1 can use this instead");
    note(method, "the method is declared here");

    if(other->getMostRecentDecl()->hasAttr<clang::AsmLabelAttr>())
      note(other, "give this a different label, or in Pony, give the \\c_api\\ "
        "type, its type alias or the method a different name");
    else
      note(other, "give this a different name, or in Pony, give the \\c_api\\ "
        "type, its type alias or the method a different name");
  }

  // Without a label, the symbol of a static variable in a function isn't its
  // name, so it can't be a method's symbol.
  bool has_symbol(clang::VarDecl* var)
  {
    return var->isFileVarDecl() ||
      (var->isStaticLocal() && var->hasAttr<clang::AsmLabelAttr>());
  }

  std::string symbol_of(clang::NamedDecl* decl)
  {
    // A later declaration can have a label that this one doesn't.
    return names_->getName(decl->getMostRecentDecl());
  }

  // Whether `decl` is a function or variable that's private to this C file.
  // That includes a function if the compiler can inline its definition and then
  // leave it out of the object file. The linker can't report a duplicate then.
  bool is_private(clang::ValueDecl* decl)
  {
    // Clang doesn't normally inline a weak function, so a call runs the
    // definition that the linker chooses, and that's the method. A weakref
    // doesn't have a symbol of its own.
    if(decl->isWeak())
      return false;

    if(!decl->isExternallyVisible())
      return true;

    clang::FunctionDecl* fun = llvm::dyn_cast<clang::FunctionDecl>(decl);
    clang::FunctionDecl* definition =
      (fun != NULL) ? fun->getDefinition() : NULL;

    if(definition == NULL)
      return false;

    // Clang gives a C inline definition GVA_AvailableExternally. For Windows,
    // that's GVA_DiscardableODR unless the definition is gnu_inline.
    clang::GVALinkage linkage = context_->GetGVALinkageForFunction(definition);
    return (linkage == clang::GVA_AvailableExternally) ||
      (linkage == clang::GVA_DiscardableODR);
  }

  clang::SourceManager& source()
  {
    return context_->getSourceManager();
  }

  clang::OptionalFileEntryRef generated_file(llvm::StringRef name)
  {
    return source().getFileManager().getOptionalFileRef(
      dir_ + PATH_SLASH + name.str());
  }

  clang::OptionalFileEntryRef file_of(clang::FunctionDecl* decl)
  {
    return source().getFileEntryRefForID(
      source().getFileID(source().getExpansionLoc(decl->getLocation())));
  }

  // The same file can have more than one path, so this compares the files and
  // not the paths. A link with a different file name isn't recognized.
  bool is_generated(clang::FunctionDecl* decl)
  {
    clang::OptionalFileEntryRef file = file_of(decl);

    if(!file)
      return false;

    clang::OptionalFileEntryRef generated = generated_file(
      llvm::sys::path::filename(file->getName()));
    return generated && (*generated == *file);
  }

  void report_name(clang::FunctionDecl* method, clang::FunctionDecl* other,
    bool is_own)
  {
    report(other, "'%0' is also the name in C of a \\c_api\\ method, and C "
      "treats this function and the method as one function in %1");
    note(method, "the method is declared here");

    // Don't suggest two C files for a package's own export.h. If the package is
    // compiled as the program, the two functions have the same symbol.
    if(is_own)
      note(other, "in Pony, give the \\c_api\\ type, its type alias or the "
        "method a different name");
    else
      note(other, "use the two functions in different C files, or in Pony, "
        "use the package by a different name, which changes the names of its "
        "header and functions in C");

    note(other, "if this is meant to be the method, remove this declaration");
  }

  // In `text`, %0 is the name of `other` and %1 is the name of the C file.
  template<unsigned N>
  void report(clang::NamedDecl* other, const char (&text)[N])
  {
    clang::OptionalFileEntryRef c_file = source().getFileEntryRefForID(
      source().getMainFileID());
    llvm::StringRef c_name = c_file ?
      llvm::sys::path::filename(c_file->getName()) : "this C file";

    clang::DiagnosticsEngine& diags = context_->getDiagnostics();
    diags.Report(other->getLocation(),
      diags.getCustomDiagID(clang::DiagnosticsEngine::Error, text))
      << other->getName() << c_name;
  }

  template<unsigned N>
  void note(clang::NamedDecl* decl, const char (&text)[N])
  {
    clang::DiagnosticsEngine& diags = context_->getDiagnostics();
    diags.Report(decl->getLocation(),
      diags.getCustomDiagID(clang::DiagnosticsEngine::Note, text));
  }

  clang::ASTContext* context_;
  std::string dir_;
  bool is_program_;
  clang::OptionalFileEntryRef own_;
  llvm::SmallPtrSet<clang::Decl*, 32> seen_;
  std::vector<clang::NamedDecl*> private_;
  llvm::StringMap<clang::FunctionDecl*> methods_;
  std::unique_ptr<clang::ASTNameGenerator> names_;
};


class ShimAction : public clang::EmitObjAction
{
public:
  // `dir` is the directory of the generated headers, or NULL.
  ShimAction(const char* dir, bool is_program)
    : dir_(dir), is_program_(is_program)
  {}

protected:
  std::unique_ptr<clang::ASTConsumer> CreateASTConsumer(
    clang::CompilerInstance& ci, llvm::StringRef file) override
  {
    std::unique_ptr<clang::ASTConsumer> emit =
      clang::EmitObjAction::CreateASTConsumer(ci, file);

    if((dir_ == NULL) || (emit == NULL))
      return emit;

    // The check comes first, so that an error stops the emitter.
    std::vector<std::unique_ptr<clang::ASTConsumer>> consumers;
    consumers.push_back(
      std::make_unique<ExportClashConsumer>(dir_, is_program_));
    consumers.push_back(std::move(emit));
    return std::make_unique<clang::MultiplexConsumer>(std::move(consumers));
  }

private:
  const char* dir_;
  bool is_program_;
};


// Compile one C shim source to an object file with the embedded clang.
static bool compile_shim(pass_opt_t* opt, ast_t* module, const char* src,
  const char* obj, const std::vector<const char*>& common_args)
{
  errors_t* errors = opt->check.errors;

  std::vector<const char*> args(common_args);

  // This directory has to come before the user's, or a file there could hide a
  // generated header.
  const char* export_include = module_export_include(module);

  if(export_include != NULL)
  {
    std::string include = std::string("-I") + export_include;
    args.push_back(stringtab(opt->strtab, include.c_str()));
  }

  // Per-module user flags, in deterministic insertion order (see the
  // module_t comment in package.c).
  for(strlist_t* p = module_c_defines(module); p != NULL;
    p = strlist_next(p))
  {
    std::string define = std::string("-D") + strlist_data(p);
    args.push_back(stringtab(opt->strtab, define.c_str()));
  }

  for(strlist_t* p = module_c_includes(module); p != NULL;
    p = strlist_next(p))
  {
    std::string include = std::string("-I") + strlist_data(p);
    args.push_back(stringtab(opt->strtab, include.c_str()));
  }

  // Without this, debug info names every shim's compile unit "<stdin>"
  // (cc1 default); gdb's source listings, coverage, and profilers then
  // can't tell shims apart.
  const char* src_base = strrchr(src, PATH_SLASH);
  src_base = (src_base != NULL) ? src_base + 1 : src;
  args.push_back("-main-file-name");
  args.push_back(src_base);

  args.push_back("-o");
  args.push_back(obj);
  args.push_back("-x");
  args.push_back("c");
  args.push_back(src);

  PonyDiagConsumer consumer(errors);

  // Invocation parsing runs outside the crash-recovery context below: gencshim
  // builds this argv itself, so a malformed-argv abort would be a ponyc bug
  // to fix, not hostile input to contain (only the string values inside
  // fixed flags are user-controlled, and clang diagnoses rather than
  // crashes on bad values).
  clang::CompilerInstance ci;
  ci.createDiagnostics(&consumer, /* ShouldOwnClient */ false);

  if(!clang::CompilerInvocation::CreateFromArgs(ci.getInvocation(), args,
    ci.getDiagnostics()))
  {
    // The argv is built by gencshim, so a parse failure is a ponyc bug; make
    // sure it can't fail the build silently if clang didn't say anything.
    if(consumer.getNumErrors() == 0)
      errorf(errors, src, "internal error: the embedded clang rejected the "
        "compiler arguments for this C shim");

    return false;
  }

  // A clang internal error that crashes or aborts (ICE, assertion) would
  // otherwise take the ponyc process down with no attribution; the
  // recovery context turns those into a per-shim failure. Not contained:
  // the exit()-flavored llvm::report_fatal_error paths, which terminate
  // the process before the context can intervene — the same exposure
  // Pony's own codegen has.
  bool ok = false;
  llvm::CrashRecoveryContext crc;

  bool ran = crc.RunSafely([&]() {
    ShimAction action(export_include, module_is_program(module));
    ok = ci.ExecuteAction(action);
  });

  if(!ran)
  {
    errorf(errors, src, "internal error while compiling C shim (the "
      "embedded clang crashed); please report this at "
      "https://github.com/ponylang/ponyc/issues");
    return false;
  }

  // Mirror the CreateFromArgs fallback above: a failure that produced no
  // diagnostic must not fail the build silently.
  if(!ok && consumer.getNumErrors() == 0)
    errorf(errors, src, "internal error: the embedded clang failed without "
      "reporting an error");

  return ok && (consumer.getNumErrors() == 0);
}


// Whether `char` is signed in the system's C libraries. This has the rules of
// isSignedCharDefault in clang/lib/Driver/ToolChains/Clang.cpp for the
// architectures that Pony supports.
static bool is_char_signed(const llvm::Triple& triple)
{
  if(triple.isRISCV())
    return false;

  return !(triple.isARM() || triple.isThumb() || triple.isAArch64()) ||
    triple.isOSDarwin() || triple.isOSWindows();
}

// Whether C's math functions report an error in errno. This has the rules of
// IsMathErrnoDefault in clang/lib/Driver/ToolChains for the systems that Pony
// supports.
static bool has_math_errno(pass_opt_t* opt, const llvm::Triple& triple)
{
  return triple.isOSWindows() ||
    (triple.isOSLinux() && !triple.isAndroid() && !target_libc_is_musl(opt));
}

// Append the cc1 arguments derived from the pass options: the target triple,
// CPU, target features (one -target-feature per comma-separated entry in the
// LLVM target-machine string), ABI and PIC relocation model. These must match
// what the Pony codegen targets, or the shim object is ABI-incompatible with
// the program it links into. Also append the platform's defaults for C code, so
// that a shim compiles as it does with the clang command. Factored out of
// gencshim so CShimTest can assert the exact argv -- in particular that an
// empty CPU omits -target-cpu entirely (codegen.c defaults a cross build's CPU
// to ""), and that a comma-separated feature string round-trips to one
// -target-feature each. The optimization level, debug info and unwind/frame
// hygiene stay inline in gencshim.
//
// `clang -### --target=<triple> -O2 -c file.c` prints the options that the
// clang command uses. These are left out:
// - options that don't change what correct C code does: the CPU to tune for
//   (-tune-cpu), code for an executable only (-pic-is-pie), frame pointers in
//   optimized code (-mframe-pointer), -enable-tlsdesc, and on macOS
//   -fregister-global-dtors-with-atexit
// - options that only matter for C++, Objective-C, warnings or debuggers
// - -fwrapv on Windows, which -fms-compatibility includes
// - branch protection for OpenBSD on arm64 (-mbranch-target-enforce and
//   -msign-return-address), which is untested
void cshim_target_args(pass_opt_t* opt, std::vector<const char*>& args)
{
  llvm::Triple triple(opt->triple);
  args.push_back("-triple");
  args.push_back(opt->triple);

  if(opt->cpu != NULL && opt->cpu[0] != '\0')
  {
    args.push_back("-target-cpu");
    args.push_back(opt->cpu);
  }

  if(opt->features != NULL && opt->features[0] != '\0')
  {
    // The features string is comma-separated (the LLVM target-machine
    // form); cc1 takes one -target-feature per feature.
    char buf[FILENAME_MAX];
    const char* p = opt->features;

    while(*p != '\0')
    {
      const char* comma = strchr(p, ',');
      size_t len = (comma != NULL) ? (size_t)(comma - p) : strlen(p);

      if(len > 0 && len < sizeof(buf))
      {
        memcpy(buf, p, len);
        buf[len] = '\0';
        args.push_back("-target-feature");
        args.push_back(stringtab(opt->strtab, buf));
      }

      p = (comma != NULL) ? comma + 1 : p + len;
    }
  }

  if(opt->abi != NULL && opt->abi[0] != '\0')
  {
    args.push_back("-target-abi");
    args.push_back(opt->abi);
  }
  else
  {
    // cc1 doesn't choose Apple's calling convention from the triple. With the
    // default convention, values passed between this C code and Pony code or
    // the system's C libraries can be wrong.
    if(triple.isOSDarwin() && triple.isAArch64())
    {
      args.push_back("-target-abi");
      args.push_back("darwinpcs");
    }
  }

  // cc1 doesn't choose these from the triple either. The clang command does.
  if(!is_char_signed(triple))
    args.push_back("-fno-signed-char");

  if(has_math_errno(opt, triple))
    args.push_back("-fmath-errno");

  // Joins a multiplication and an addition into one operation, if the CPU has
  // it.
  args.push_back("-ffp-contract=on");

  // Microsoft's compiler never assumes that pointers to different types point
  // to different memory.
  if(triple.isWindowsMSVCEnvironment())
    args.push_back("-relaxed-aliasing");

  if(triple.isOSDarwin())
  {
    args.push_back("-fdefine-target-os-macros");
    args.push_back("-fblocks");
    args.push_back("-stack-protector");
    args.push_back("1");
    // Apple's malloc doesn't align memory to more than this.
    args.push_back("-fmax-type-align=16");
  }

  if(triple.isOSOpenBSD())
  {
    // This level protects more functions than Apple's.
    args.push_back("-stack-protector");
    args.push_back("2");
  }

  // The system's C compiler uses emulated thread-local storage. C code that's
  // compiled without it can't use a thread-local variable of a library that has
  // it.
  if(triple.hasDefaultEmulatedTLS())
    args.push_back("-femulated-tls");

  if(target_enforces_branch_tracking(opt->triple))
  {
    args.push_back("-fcf-protection=branch");
    args.push_back("-fno-jump-tables");
  }

  if(opt->pic)
  {
    args.push_back("-mrelocation-model");
    args.push_back("pic");
    args.push_back("-pic-level");
    args.push_back("2");
  }
}


void cshim_optimization_args(pass_opt_t* opt, std::vector<const char*>& args)
{
  if(!opt->release)
  {
    args.push_back("-O0");
    return;
  }

  // cc1 doesn't turn on the vectorizers at -O2. The clang command does.
  args.push_back("-O2");
  args.push_back("-vectorize-loops");
  args.push_back("-vectorize-slp");
}


bool gencshim(ast_t* program, pass_opt_t* opt)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);
  pony_assert(opt != NULL);

  errors_t* errors = opt->check.errors;

  // gencshim is not an AST pass with per-node re-entry flags, so guard
  // explicitly: a second ast_passes_program over the same program (a
  // resumable compile session) must not recompile shims and record their
  // objects a second time. The flag is set up front, so a re-run after a
  // FAILED run (the orphan-directive error below, or a partial compile) returns
  // true and proceeds as if the shims succeeded — the orphan error won't
  // re-fire and an incomplete object set could be linked. That is safe only
  // because no in-tree caller re-runs after gencshim returns false; a future
  // resumable-compile embedder must not rely on retrying a failed run.
  if(program_gencshim_done(program))
    return true;

  program_set_gencshim_done(program);

  // Single module walk: detect whether any shims exist (the fast-path
  // signal) and, in the same pass, reject cdefine:/cincludedir: directives in
  // a module with no C sources. Those flags only affect .c files in the
  // same module, so such a directive is always inert — almost always the
  // user put it in the consuming module instead of the one holding the
  // shim. Checked here rather than at the use handler so the inline-source
  // tests for scheme handling (which carry no .c) needn't move to disk, and
  // because it's a module-level property: one error per module, not one
  // per directive. Consequence: unlike the other cdefine:/cincludedir: errors
  // (bad identifier, duplicate name) which fire in the scope pass, this orphan
  // error surfaces only at PASS_C and later, so `ponyc --pass verify` won't
  // catch it. A real build always runs PASS_C, so it always fires there.
  bool any = false;
  bool orphan_free = true;

  for(ast_t* module = ast_child(program); module != NULL;
    module = ast_sibling(module))
  {
    bool has_sources = module_c_sources(module) != NULL;

    if(has_sources)
      any = true;

    bool has_flags = (module_c_defines(module) != NULL)
      || (module_c_includes(module) != NULL);

    if(has_flags && !has_sources)
    {
      ast_t* site = module_c_first_flag_use(module);

      if(site != NULL)
        ast_error(errors, site, "cdefine:/cincludedir: in a module with no C "
          "source files; these flags only apply to .c files in the same "
          "module, so this directive has no effect");
      else
        errorf(errors, NULL, "cdefine:/cincludedir: in a module with no C "
          "source files");

      orphan_free = false;
    }
  }

  if(!orphan_free)
    return false;

  if(!any)
    return true;

  // The target description comes from codegen_pass_init; every in-tree
  // driver runs it at startup. An embedder that skips it would otherwise
  // crash on the NULL triple below instead of getting an attributed abort.
  pony_assert(opt->triple != NULL);

  if(opt->verbosity >= VERBOSITY_MINIMAL)
    fprintf(stderr, "Compiling C shims\n");

  // In-tree programs (ponyc-compiler's main, the test harness) register the
  // LLVM target backends at process startup via codegen_llvm_init, before
  // gencshim can run. These idempotent calls are defensive coverage for
  // libponyc embedders that skip that init; clang needs the backends
  // registered to emit objects.
  llvm::InitializeAllTargetInfos();
  llvm::InitializeAllTargets();
  llvm::InitializeAllTargetMCs();
  llvm::InitializeAllAsmPrinters();
  llvm::InitializeAllAsmParsers();

  llvm::CrashRecoveryContext::Enable();

  const char* resource_dir = clang_resource_dir(opt, errors);

  if(resource_dir == NULL)
    return false;

  const char* sysroot = c_shim_sysroot(opt, errors);

  if(sysroot == NULL)
    return false;

  // Arguments shared by every shim in the program: the cc1 target and
  // header-search setup, matching the target the Pony codegen uses.
  std::vector<const char*> common;
  char buf[FILENAME_MAX];

  // Factored out so it has an asserting test -- see cshim_target_args above.
  cshim_target_args(opt, common);

  cshim_optimization_args(opt, common);

  if(!opt->release && !opt->strip_debug)
    common.push_back("-debug-info-kind=standalone");

  // Driver hygiene defaults that cc1 alone omits. Unwind tables keep
  // backtraces (crash reporters, perf, gdb) working through shim frames in
  // optimised builds; the frame pointer matches the driver's -O0 behavior.
  common.push_back("-funwind-tables=2");

  if(!opt->release)
    common.push_back("-mframe-pointer=all");

  // Our consumer formats every diagnostic itself; without this, clang's
  // caret printer also emits its own "N errors generated." tally to stderr.
  common.push_back("-fno-caret-diagnostics");

  // glibc's headers condition on __GNUC__; the driver always claims this
  // baseline, so mimic it — but only off-Windows. clang's driver pushes
  // -fgnuc-version ONLY when ms-compatibility is off (Clang.cpp), leaving
  // __GNUC__ undefined for MSVC targets; the MS-compat flags that replace it
  // for Windows are added in add_system_include_args, where vcvars is found.
  if(!target_is_windows(opt->triple))
    common.push_back("-fgnuc-version=4.2.1");

  common.push_back("-resource-dir");
  common.push_back(resource_dir);

  // Builtin headers and system headers, ordered the way the driver orders
  // them: builtins first in general, but on musl AFTER the system
  // directories — musl systems prefer /usr/include's copies of the shared
  // headers, and the vendored driver does the same (clang's
  // ToolChains/Linux.cpp). Diverging here would give Alpine shims
  // different headers than every other clang compile on that platform.
  // Detect musl the same way the ELF linker does, so a shim's header ordering
  // and the executable's dynamic linker never disagree about the target libc.
  bool builtin_include_last = target_libc_is_musl(opt);

  int written = snprintf(buf, sizeof(buf), "%s%cinclude", resource_dir,
    PATH_SLASH);

  if((written < 0) || ((size_t)written >= sizeof(buf)))
  {
    errorf(errors, NULL, "clang's resource include path is too long");
    return false;
  }

  const char* builtin_include = stringtab(opt->strtab, buf);

  if(!builtin_include_last)
  {
    common.push_back("-internal-isystem");
    common.push_back(builtin_include);
  }

  if(!add_system_include_args(opt, sysroot, common, errors))
    return false;

  if(builtin_include_last)
  {
    common.push_back("-internal-isystem");
    common.push_back(builtin_include);
  }

  // Like stdlib discovery, ponyc's own headers resolve relative to the
  // running compiler binary.
  add_pony_include_args(opt, common, errors);

  // -isysroot is a POSIX/Darwin sysroot; it's meaningless to the MSVC header
  // search, which add_system_include_args resolves via vcvars. On a native
  // Windows build sysroot is "" anyway, but guard it so a stray --sysroot
  // can't push a flag the Windows toolchain ignores.
  if((sysroot[0] != '\0') && !target_is_windows(opt->triple))
  {
    common.push_back("-isysroot");
    common.push_back(sysroot);
  }

  const char* output = (opt->output != NULL) ? opt->output : ".";

  // codegen creates the output directory too, but gencshim runs first; without
  // this, -o <new-dir> would fail only for programs with shims.
  pony_mkdir(output);

  // Object names carry the program name (like the Pony object does) so two
  // programs sharing a shim module and an output directory don't collide
  // on shim objects.
  const char* prog_name;

  if((opt->bin_name != NULL) && (opt->bin_name[0] != '\0'))
    prog_name = opt->bin_name;
  else
    prog_name = module_filename(ast_child(program));

  bool ok = true;
  size_t index = 0;

  for(ast_t* module = ast_child(program); module != NULL;
    module = ast_sibling(module))
  {
    for(strlist_t* s = module_c_sources(module); s != NULL;
      s = strlist_next(s))
    {
      const char* src = strlist_data(s);

      // Object name: <program>-<source base>.shim.<index>.o in the output
      // directory. The index makes names unique when same-named sources
      // appear in different modules; the .shim. marker separates these
      // from the Pony object.
      const char* base = strrchr(src, PATH_SLASH);
      base = (base != NULL) ? base + 1 : src;

      size_t base_len = strlen(base);
      if(base_len > 2 && strcmp(base + base_len - 2, ".c") == 0)
        base_len -= 2;

      int written = snprintf(buf, sizeof(buf),
        "%s%c%s-%.*s.shim." __zu ".o", output, PATH_SLASH, prog_name,
        (int)base_len, base, index);

      if((written < 0) || ((size_t)written >= sizeof(buf)))
      {
        errorf(errors, src, "output path for C shim object is too long");
        ok = false;
        index++;
        continue;
      }

      const char* obj = stringtab(opt->strtab, buf);

      if(opt->verbosity >= VERBOSITY_INFO)
        fprintf(stderr, " %s\n", src);

      if(compile_shim(opt, module, src, obj, common))
        program_add_c_object(program, obj);
      else
        ok = false;

      index++;
    }
  }

  return ok;
}


static const char* c_type_for_pony_primitive(const char* name)
{
  if(strcmp(name, "Bool") == 0) return "bool";
  if(strcmp(name, "I8") == 0) return "int8_t";
  if(strcmp(name, "I16") == 0) return "int16_t";
  if(strcmp(name, "I32") == 0) return "int32_t";
  if(strcmp(name, "I64") == 0) return "int64_t";
  if(strcmp(name, "ILong") == 0) return "long";
  if(strcmp(name, "ISize") == 0) return "intptr_t";
  if(strcmp(name, "U8") == 0) return "uint8_t";
  if(strcmp(name, "U16") == 0) return "uint16_t";
  if(strcmp(name, "U32") == 0) return "uint32_t";
  if(strcmp(name, "U64") == 0) return "uint64_t";
  if(strcmp(name, "ULong") == 0) return "unsigned long";
  if(strcmp(name, "USize") == 0) return "size_t";
  if(strcmp(name, "F32") == 0) return "float";
  if(strcmp(name, "F64") == 0) return "double";
  if(strcmp(name, "None") == 0) return "void";
  return NULL;
}


static const char* pony_to_c_type(reach_type_t* t)
{
  if(t->underlying != TK_PRIMITIVE)
    return NULL;

  ast_t* def = (ast_t*)ast_data(t->ast);
  return c_type_for_pony_primitive(ast_name(ast_child(def)));
}


static bool emit_c_struct_def(printbuf_t* buf, reach_type_t* t,
  errors_t* errors, strtable_t* strtab)
{
  pony_assert(t->underlying == TK_STRUCT);

  if(t->field_count == 0)
  {
    ast_error(errors, t->ast,
      "zero-field structs are not supported with \\by_value\\ FFI");
    return false;
  }

  ast_t* def = (ast_t*)ast_data(t->ast);

  bool packed = ast_has_annotation(def, "packed", strtab);

  if(packed)
    printbuf(buf, "struct __attribute__((packed)) __pony_%s {", t->name);
  else
    printbuf(buf, "struct __pony_%s {", t->name);

  ast_t* members = ast_childidx(def, 4);

  for(uint32_t i = 0; i < t->field_count; i++)
  {
    reach_type_t* ft = t->fields[i].type;
    ast_t* member = ast_childidx(members, i);
    const char* fname = ast_name(ast_child(member));

    if(ft->underlying == TK_STRUCT && t->fields[i].embed)
    {
      ast_error(errors, t->ast,
        "nested embedded structs are not yet supported with \\by_value\\");
      return false;
    }

    if(ft->underlying == TK_PRIMITIVE)
    {
      ast_t* ft_def = (ast_t*)ast_data(ft->ast);
      const char* pony_name = ast_name(ast_child(ft_def));

      if((strcmp(pony_name, "I128") == 0) ||
        (strcmp(pony_name, "U128") == 0))
      {
        ast_error(errors, t->ast,
          "struct field '%s' has type '%s' which is not supported with "
          "\\by_value\\", fname, pony_name);
        return false;
      }

      const char* c_name = pony_to_c_type(ft);

      if(c_name == NULL)
      {
        ast_error(errors, t->ast,
          "struct field '%s' has type '%s' which cannot be represented in C",
          fname, pony_name);
        return false;
      }

      printbuf(buf, " %s __f%d;", c_name, (int)i);
    }
    else if(is_pointer(ft->ast) || is_nullable_pointer(ft->ast))
    {
      printbuf(buf, " void* __f%d;", (int)i);
    }
    else if(ft->underlying == TK_STRUCT)
    {
      ast_error(errors, t->ast,
        "nested struct fields are not yet supported with \\by_value\\ FFI "
        "(field '%s')", fname);
      return false;
    }
    else
    {
      ast_error(errors, t->ast,
        "struct field '%s' has a type that cannot be represented in C "
        "for \\by_value\\ FFI", fname);
      return false;
    }
  }

  printbuf(buf, " };\n");
  return true;
}


bool generate_thunk_source(printbuf_t* buf, const char* f_name,
  reach_type_t** param_types, bool* param_by_value, size_t param_count,
  reach_type_t* ret_type, bool ret_is_struct,
  errors_t* errors, strtable_t* strtab)
{
  printbuf(buf, "#include <stdint.h>\n#include <stdbool.h>\n#include <stddef.h>\n");

  // reach_type returns the same pointer for the same type, so pointer
  // equality deduplicates.
  for(size_t i = 0; i < param_count; i++)
  {
    if(!param_by_value[i])
      continue;

    bool already_emitted = false;
    for(size_t j = 0; j < i; j++)
    {
      if(param_by_value[j] && param_types[j] == param_types[i])
      {
        already_emitted = true;
        break;
      }
    }

    if(!already_emitted)
    {
      if(!emit_c_struct_def(buf, param_types[i], errors, strtab))
        return false;
    }
  }

  if(ret_is_struct)
  {
    bool already_emitted = false;
    for(size_t i = 0; i < param_count; i++)
    {
      if(param_by_value[i] && param_types[i] == ret_type)
      {
        already_emitted = true;
        break;
      }
    }
    if(!already_emitted)
    {
      if(!emit_c_struct_def(buf, ret_type, errors, strtab))
        return false;
    }
  }

  printbuf(buf, "extern ");

  if(ret_is_struct)
  {
    printbuf(buf, "struct __pony_%s", ret_type->name);
  }
  else
  {
    const char* c_ret = pony_to_c_type(ret_type);

    if(c_ret != NULL)
      printbuf(buf, "%s", c_ret);
    else
      printbuf(buf, "void*");
  }

  printbuf(buf, " %s(", f_name);

  for(size_t i = 0; i < param_count; i++)
  {
    if(i > 0)
      printbuf(buf, ", ");

    if(param_by_value[i])
    {
      printbuf(buf, "struct __pony_%s", param_types[i]->name);
    }
    else if(param_types[i]->underlying == TK_PRIMITIVE)
    {
      const char* c_name = pony_to_c_type(param_types[i]);
      printbuf(buf, "%s", (c_name != NULL) ? c_name : "void*");
    }
    else
    {
      printbuf(buf, "void*");
    }
  }

  if(param_count == 0)
    printbuf(buf, "void");

  printbuf(buf, ");\n");

  // Pony passes struct arguments as pointers; the thunk dereferences
  // them for the C ABI.
  if(ret_is_struct)
  {
    printbuf(buf, "void __pony_thunk_%s(struct __pony_%s* __ret",
      f_name, ret_type->name);

    for(size_t i = 0; i < param_count; i++)
    {
      if(param_by_value[i])
      {
        printbuf(buf, ", struct __pony_%s* __p%d",
          param_types[i]->name, (int)i);
      }
      else if(param_types[i]->underlying == TK_PRIMITIVE)
      {
        const char* c_name = pony_to_c_type(param_types[i]);
        printbuf(buf, ", %s __p%d", (c_name != NULL) ? c_name : "void*",
          (int)i);
      }
      else
      {
        printbuf(buf, ", void* __p%d", (int)i);
      }
    }

    printbuf(buf, ") { *__ret = %s(", f_name);
  }
  else
  {
    const char* c_ret = pony_to_c_type(ret_type);

    if(c_ret != NULL)
      printbuf(buf, "%s", c_ret);
    else
      printbuf(buf, "void*");

    printbuf(buf, " __pony_thunk_%s(", f_name);

    for(size_t i = 0; i < param_count; i++)
    {
      if(i > 0)
        printbuf(buf, ", ");

      if(param_by_value[i])
      {
        printbuf(buf, "struct __pony_%s* __p%d",
          param_types[i]->name, (int)i);
      }
      else if(param_types[i]->underlying == TK_PRIMITIVE)
      {
        const char* c_name = pony_to_c_type(param_types[i]);
        printbuf(buf, "%s __p%d", (c_name != NULL) ? c_name : "void*",
          (int)i);
      }
      else
      {
        printbuf(buf, "void* __p%d", (int)i);
      }
    }

    bool is_void = (c_ret != NULL) && (strcmp(c_ret, "void") == 0);

    if(is_void)
      printbuf(buf, ") { %s(", f_name);
    else
      printbuf(buf, ") { return %s(", f_name);
  }

  for(size_t i = 0; i < param_count; i++)
  {
    if(i > 0)
      printbuf(buf, ", ");

    if(param_by_value[i])
      printbuf(buf, "*__p%d", (int)i);
    else
      printbuf(buf, "__p%d", (int)i);
  }

  printbuf(buf, "); }\n");
  return true;
}


LLVMModuleRef compile_ffi_thunk(compile_t* c, pass_opt_t* opt,
  const char* source)
{
  errors_t* errors = opt->check.errors;

  std::vector<const char*> args;
  cshim_target_args(opt, args);

  args.push_back(opt->release ? "-O2" : "-O0");

  if(!opt->release && !opt->strip_debug)
    args.push_back("-debug-info-kind=standalone");

  args.push_back("-funwind-tables=2");

  if(!opt->release)
    args.push_back("-mframe-pointer=all");

  args.push_back("-fno-caret-diagnostics");

  if(!target_is_windows(opt->triple))
    args.push_back("-fgnuc-version=4.2.1");

  const char* resource_dir = clang_resource_dir(opt, errors);

  if(resource_dir == NULL)
    return NULL;

  args.push_back("-resource-dir");
  args.push_back(resource_dir);

  const char* sysroot = c_shim_sysroot(opt, errors);

  if(sysroot == NULL)
    return NULL;

  char builtin_buf[FILENAME_MAX];
  int bw = snprintf(builtin_buf, sizeof(builtin_buf), "%s%cinclude",
    resource_dir, PATH_SLASH);

  if((bw < 0) || ((size_t)bw >= sizeof(builtin_buf)))
  {
    errorf(errors, NULL, "clang's resource include path is too long");
    return NULL;
  }

  const char* builtin_include = stringtab(opt->strtab, builtin_buf);

  bool builtin_include_last = target_libc_is_musl(opt);

  if(!builtin_include_last)
  {
    args.push_back("-internal-isystem");
    args.push_back(builtin_include);
  }

  if(!add_system_include_args(opt, sysroot, args, errors))
    return NULL;

  if(builtin_include_last)
  {
    args.push_back("-internal-isystem");
    args.push_back(builtin_include);
  }

  if((sysroot[0] != '\0') && !target_is_windows(opt->triple))
  {
    args.push_back("-isysroot");
    args.push_back(sysroot);
  }

  const char* virtual_path = "__pony_thunk.c";

  args.push_back("-x");
  args.push_back("c");
  args.push_back(virtual_path);

  PonyDiagConsumer consumer(errors);

  clang::CompilerInstance ci;
  ci.createDiagnostics(&consumer, false);

  if(!clang::CompilerInvocation::CreateFromArgs(ci.getInvocation(), args,
    ci.getDiagnostics()))
  {
    if(consumer.getNumErrors() == 0)
      errorf(errors, NULL,
        "internal error: clang rejected arguments for FFI thunk");
    return NULL;
  }

  std::unique_ptr<llvm::MemoryBuffer> src_buf =
    llvm::MemoryBuffer::getMemBufferCopy(source, virtual_path);
  ci.getPreprocessorOpts().addRemappedFile(virtual_path, src_buf.release());

  llvm::CrashRecoveryContext::Enable();

  llvm::LLVMContext* ctx = llvm::unwrap(c->context);
  clang::EmitLLVMOnlyAction action(ctx);

  bool ok = false;
  llvm::CrashRecoveryContext crc;

  bool ran = crc.RunSafely([&]() {
    ok = ci.ExecuteAction(action);
  });

  if(!ran)
  {
    errorf(errors, NULL, "internal error while compiling FFI thunk "
      "(the embedded clang crashed)");
    return NULL;
  }

  if(!ok && consumer.getNumErrors() == 0)
    errorf(errors, NULL, "internal error: the embedded clang failed without "
      "reporting an error");

  if(!ok || consumer.getNumErrors() > 0)
    return NULL;

  std::unique_ptr<llvm::Module> mod = action.takeModule();

  if(!mod)
  {
    errorf(errors, NULL, "internal error: clang produced no module for thunk");
    return NULL;
  }

  // Two packages can declare a C function with different signedness, and their
  // thunks share one LLVM declaration of it after linking. LLVM sign-extends an
  // argument if either the call or that declaration has signext, so attributes
  // on the declaration could change the other package's argument. Only the
  // calls keep them. LLVM's reference says that both must have them, but its
  // code generators accept either, and one declaration can't match two packages
  // that disagree.
  //
  // On a result, signext or zeroext means that the C function already extended
  // it, which is wrong if the FFI declaration has the wrong signedness. Without
  // them, the thunk extends the result itself where the calling convention
  // needs that.
  for(llvm::Function& f : *mod)
  {
    if(f.isDeclaration())
    {
      f.removeRetAttr(llvm::Attribute::SExt);
      f.removeRetAttr(llvm::Attribute::ZExt);

      for(unsigned i = 0; i < f.arg_size(); i++)
      {
        f.removeParamAttr(i, llvm::Attribute::SExt);
        f.removeParamAttr(i, llvm::Attribute::ZExt);
      }
    }

    for(llvm::Instruction& inst : llvm::instructions(f))
    {
      llvm::CallBase* call = llvm::dyn_cast<llvm::CallBase>(&inst);

      if(call != NULL)
      {
        call->removeRetAttr(llvm::Attribute::SExt);
        call->removeRetAttr(llvm::Attribute::ZExt);
      }
    }
  }

  return llvm::wrap(mod.release());
}
