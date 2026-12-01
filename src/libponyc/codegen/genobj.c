#include "genobj.h"
#include "../pkg/package.h"
#include "../../common/create_file.h"
#include <errno.h>
#include <string.h>

#ifdef PLATFORM_IS_WINDOWS
#  include <io.h>
#  define unlink_file _unlink
#else
#  include <unistd.h>
#  define unlink_file unlink
#endif

static bool write_ir(compile_t* c, LLVMModuleRef module, const char* file_o)
{
  errors_t* errors = c->opt->check.errors;

  if(c->opt->verbosity >= VERBOSITY_MINIMAL)
    fprintf(stderr, "Writing %s\n", file_o);

  int fd = ponyint_create_file_fd(file_o, 0666, PONY_CREATE_TEXT);

  if(fd == -1)
  {
    errorf(errors, NULL, "couldn't write IR to %s: %s", file_o,
      strerror(errno));
    return false;
  }

  int err = LLVMPrintModuleToFd(module, fd);

  if(err != 0)
  {
    errorf(errors, NULL, "couldn't write IR to %s: %s", file_o,
      strerror(err));
    unlink_file(file_o);
    return false;
  }

  return true;
}

const char* genobj(compile_t* c)
{
  if(c->per_module_count > 0)
  {
    for(size_t i = 0; i < c->per_module_count; i++)
    {
      const char* mod_sym = c->per_module_states[i].module_symbol;
      const char* suffix_name;
      if(mod_sym != NULL)
        suffix_name = mod_sym;
      else if(i == 0)
        suffix_name = "main";
      else
        suffix_name = module_filename(c->per_module_states[i].pony_module);
      char suffix[256];
      snprintf(suffix, sizeof(suffix), ".%s.ll", suffix_name);
      const char* file_o = suffix_filename(c, c->opt->output, "",
        c->filename, suffix);

      if(!write_ir(c, c->per_module_states[i].module, file_o))
        return NULL;
    }

    return c->filename;
  }

  const char* file_o = suffix_filename(c, c->opt->output, "", c->filename,
    ".ll");

  if(!write_ir(c, c->module, file_o))
    return NULL;

  return file_o;
}
