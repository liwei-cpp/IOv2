// Doubt 8 at run time: does the address fork_backend.h's pin_image_of compares fall in an image's
// __TEXT segment? The same search as pin_image_of, for a function pointer as register_fork_handlers
// passes it (reinterpret_cast, as is) and with its pointer-authentication signature stripped.
// Built for arm64 and arm64e; arm64e only runs where third-party arm64e code is allowed.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <mach-o/dyld.h>
#include <mach-o/loader.h>

static void handler() {}

static long image_holding(const void* addr) {
    const auto target = reinterpret_cast<std::uintptr_t>(addr);
    for (std::uint32_t i = 0, n = _dyld_image_count(); i < n; ++i) {
        const auto* header = reinterpret_cast<const mach_header_64*>(_dyld_get_image_header(i));
        if (header == nullptr || header->magic != MH_MAGIC_64) {
            continue;
        }
        const auto slide = static_cast<std::uintptr_t>(_dyld_get_image_vmaddr_slide(i));
        const auto* cmd  = reinterpret_cast<const load_command*>(header + 1);
        for (std::uint32_t c = 0; c < header->ncmds; ++c) {
            if (cmd->cmd == LC_SEGMENT_64) {
                const auto* seg = reinterpret_cast<const segment_command_64*>(cmd);
                if (std::strncmp(seg->segname, SEG_TEXT, sizeof seg->segname) == 0
                    && target - (seg->vmaddr + slide) < seg->vmsize) {
                    return static_cast<long>(i);
                }
            }
            cmd = reinterpret_cast<const load_command*>(reinterpret_cast<const char*>(cmd) + cmd->cmdsize);
        }
    }
    return -1;
}

int main() {
    const void* raw = reinterpret_cast<const void*>(&handler);
#if __has_feature(ptrauth_calls)
    const void* stripped = __builtin_ptrauth_strip(raw, 0);
    const int ptrauth    = 1;
#else
    const void* stripped = raw;
    const int ptrauth    = 0;
#endif
    std::printf("ptrauth_calls=%d raw=%p stripped=%p image(raw)=%ld image(stripped)=%ld\n", ptrauth, raw, stripped,
        image_holding(raw), image_holding(stripped));
}
