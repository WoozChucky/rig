// all.cpp: every source file of the compiler except main.cpp, for the unity
// build. rig.cpp includes this and main.cpp; the unit tests include this and
// their own main. A new source file is added here, nowhere else.

#include "common.cpp"
#include "base.cpp"
// Early, right after base.cpp (whose types it needs), so a build without the
// build scripts' stamp stops at version.h's #error before the rest of the
// compiler is compiled.
#include "version.cpp"
#ifdef _WIN32
#include "os_windows.cpp"
#else
#include "os_linux.cpp"
#endif
#include "archive.cpp"
#include "diag.cpp"
#include "tokens.cpp"
#include "lexer.cpp"
#include "ast.cpp"
#include "parser.cpp"
#include "cache.cpp"
#include "load.cpp"
// rig test's program, made from a loaded one before it's checked.
#include "test_build.cpp"
#include "types.cpp"
#include "checker.cpp"
#include "check_expr.cpp"
#include "check_run.cpp"
#include "check_generic.cpp"
// What every written name means, for an editor: read from the checked tree.
#include "names.cpp"
#include "ir.cpp"
#include "c_abi.cpp"
#include "lower.cpp"
#include "thunk.cpp"
#include "interp_c_functions.cpp"
#include "interp.cpp"
#include "run.cpp"
#include "compiler_module.cpp"
#include "llvm_backend.cpp"
#include "llvm_compression_stubs.cpp"
#include "link.cpp"
#include "library.cpp"
#ifdef _WIN32
#include "link_windows.cpp"
#elif defined(__APPLE__)
#include "link_macos.cpp"
#else
#include "link_linux.cpp"
#endif
#include "build_report.cpp"
#include "driver.cpp"
// The network's code, right before package.cpp, its only user: what both
// hosts share, then the host's transport.
#include "net.cpp"
#ifdef _WIN32
#include "net_windows.cpp"
#else
#include "net_linux.cpp"
#endif
#include "package.cpp"
// rig bindings: its command (bindings.cpp), the layout check of what it
// writes, which loads and checks it as Rig (bindings_check.cpp), then
// libclang's table and its loading, which only that command uses
// (bindings_clang.cpp).
#include "bindings.cpp"
#include "bindings_check.cpp"
#include "bindings_clang.cpp"
// rig lsp, the language server (lsp.h), and JSON, which it speaks and which
// rig lsp-check writes its index in (json.h); then the server's threads and
// children (lsp_os.h), the host's, its documents (lsp_text.h), the index
// rig lsp-check writes read into memory (lsp_index.h), its programs
// (lsp_programs.h), rig lsp-check, the checker it runs as its child
// (lsp_check.h), its scheduler (lsp_checks.h), the diagnostics it
// publishes (lsp_diagnostics.h), what its questions about the code read in
// an index (lsp_navigation.h), what its completion, signature help and
// inlay hints read in the text before the cursor and an index
// (lsp_completion.h), what its rename reads in an index and the texts
// (lsp_rename.h) and the server (lsp.h).
#include "json.cpp"
#ifdef _WIN32
#include "lsp_os_windows.cpp"
#else
#include "lsp_os_linux.cpp"
#endif
#include "lsp_text.cpp"
#include "lsp_index.cpp"
#include "lsp_programs.cpp"
#include "lsp_check.cpp"
#include "lsp_checks.cpp"
#include "lsp_diagnostics.cpp"
#include "lsp_navigation.cpp"
#include "lsp_completion.cpp"
#include "lsp_rename.cpp"
#include "lsp.cpp"
