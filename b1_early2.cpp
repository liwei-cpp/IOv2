// TU 2: a function-local static holding a copyable_mutex, constructed by TU 1's initializer, so
// before copyable_mutex_fork_state's destructor is registered: destroyed after it.
#include <IOv2/common/copyable_mutex.h>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
struct logger {
    IOv2::copyable_mutex<> m; std::string buf;
    void add(const char* s) { std::lock_guard g(m); buf += s; }
    ~logger() { try { std::lock_guard g(m); std::printf("[%d] flush %s\n", (int)getpid(), buf.c_str()); }
                catch (const std::exception& e) { std::printf("LOST: %s\n", e.what()); } std::fflush(stdout); }
};
void log_line(const char* s) { static logger l; l.add(s); }
int main() { pid_t p = fork(); if (p == 0) std::exit(0); int st; waitpid(p, &st, 0); return st; }
