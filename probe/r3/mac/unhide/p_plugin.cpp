// Plugin P. With -DWITH_IOV2 it includes copyable_mutex.h in header-only mode, whose
// fork_backend pins the image on macOS through dlopen(name, RTLD_LAZY). Built like a user of
// IOv2's CMake package: _POSIX_C_SOURCE, no _DARWIN_C_SOURCE.
#ifdef WITH_IOV2
#include <IOv2/common/copyable_mutex.h>
#endif
// A weak definition both P and Q have, with different bodies (version skew between plugins).
inline int skew_var = 1;
__attribute__((noinline)) inline int skew_fn() { return 1; }
extern "C" __attribute__((visibility("default"))) int p_marker() { return skew_var + skew_fn(); }
