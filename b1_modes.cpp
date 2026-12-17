#include <IOv2/io/objects/objects.h>
#include <IOv2/io/traits/char_and_str.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/wait.h>
#include <unistd.h>
// argv[1]: none | cout (child writes to cout) | all (child touches each stream) | grand
int main(int argc, char** argv)
{
    const char* m = argc > 1 ? argv[1] : "none";
    pid_t p = ::fork();
    if (p == 0)
    {
        if (!std::strcmp(m, "cout")) IOv2::cout << "child\n";
        if (!std::strcmp(m, "nofork")) ::_exit(0);
        std::exit(0);
    }
    int st; ::waitpid(p, &st, 0);
    std::fprintf(stderr, "%-7s child %s %d\n", m, WIFSIGNALED(st) ? "signal" : "exit", WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st));
    // the parent itself exits normally
}
