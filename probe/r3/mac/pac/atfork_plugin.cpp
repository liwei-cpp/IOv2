#include <IOv2/common/copyable_mutex.h>
extern "C" __attribute__((visibility("default"))) const void* plugin_fork_state_addr() { return &IOv2::detail::copyable_mutex_fork_state; }
extern "C" __attribute__((visibility("default"))) IOv2::copyable_mutex<>* plugin_mutex() { static IOv2::copyable_mutex<> m; return &m; }
extern "C" __attribute__((visibility("default"))) unsigned plugin_gen() { return IOv2::detail::copyable_mutex_fork_state.generation.load(); }
