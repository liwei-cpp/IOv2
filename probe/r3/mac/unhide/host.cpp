// argv: P.so Q.so (L|G for P)
// "P visible via RTLD_DEFAULT" = P was taken out of hiding; q_* = 1 means Q's weak references
// were coalesced into P's definitions, 2 means Q kept its own.
#include <dlfcn.h>
#include <cstdio>
int main(int argc, char** argv)
{
    int fp = RTLD_NOW | ((argc > 3 && argv[3][0] == 'G') ? RTLD_GLOBAL : RTLD_LOCAL);
    void* hp = dlopen(argv[1], fp);
    if (!hp) { std::printf("dlopen P: %s\n", dlerror()); return 2; }
    bool visible = dlsym(RTLD_DEFAULT, "p_marker") != nullptr;
    void* hq = dlopen(argv[2], RTLD_NOW | RTLD_LOCAL);
    if (!hq) { std::printf("dlopen Q: %s\n", dlerror()); return 2; }
    auto qv = (int (*)())dlsym(hq, "q_skew_var");
    auto qf = (int (*)())dlsym(hq, "q_skew_fn");
    std::printf("P=%s mode=%s: P visible via RTLD_DEFAULT=%s  q_skew_var=%d  q_skew_fn=%d\n",
                argv[1], (fp & RTLD_GLOBAL) ? "GLOBAL" : "LOCAL", visible ? "yes" : "no", qv(), qf());
}
