// Plugin Q, loaded after P with RTLD_LOCAL. Same weak names as P, different bodies.
inline int skew_var = 2;
__attribute__((noinline)) inline int skew_fn() { return 2; }
extern "C" __attribute__((visibility("default"))) int q_skew_var() { return skew_var; }
extern "C" __attribute__((visibility("default"))) int q_skew_fn() { return skew_fn(); }
