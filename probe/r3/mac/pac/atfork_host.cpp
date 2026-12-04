// A host that does not use IOv2: dlopen a header-only plugin (whose copyable_mutex.h registers a
// pthread_atfork child handler when the plugin loads), use it, optionally dlclose it, then fork.
// "keep" is the control; "unload" leaves the handler pointing into the unloaded plugin if the C
// library does not drop it.
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <sys/wait.h>
#include <unistd.h>
int main(int argc, char** argv)
{
    const bool unload = argc > 2 && std::strcmp(argv[2], "unload") == 0;
    void* h = dlopen(argv[1], RTLD_NOW);
    if (!h) { std::printf("dlopen: %s\n", dlerror()); return 1; }
    auto pm = reinterpret_cast<void* (*)()>(dlsym(h, "plugin_mutex"));
    std::printf("plugin mutex %p\n", pm());
    if (unload)
    {
        dlclose(h);
        std::printf("still loaded after dlclose: %s\n",
                    dlopen(argv[1], RTLD_NOW | RTLD_NOLOAD) ? "yes" : "no");
    }
    std::fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) _exit(0);
    int st = 0;
    waitpid(pid, &st, 0);
    if (WIFSIGNALED(st))
        std::printf("fork: child killed by signal %d (%s)\n", WTERMSIG(st), strsignal(WTERMSIG(st)));
    else
        std::printf("fork: child exited %d\n", WEXITSTATUS(st));
}
