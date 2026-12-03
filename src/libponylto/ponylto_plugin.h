#ifndef LIBPONYLTO_PONYLTO_PLUGIN_H
#define LIBPONYLTO_PONYLTO_PLUGIN_H

#include <llvm/Plugins/PassPlugin.h>

// Returns libponylto's plugin information. Its RegisterPassBuilderCallbacks
// adds libponylto's passes to a PassBuilder's pipelines. lld gets the
// information through LLVM's static plugin mechanism.
::llvm::PassPluginLibraryInfo getPonyLTOPluginInfo();

#endif
