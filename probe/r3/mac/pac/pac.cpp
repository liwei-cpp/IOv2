// What address does pin_image_of compare on arm64e? Mimics fork_backend.h:136-141:
// register_fork_child(void (*handler)()) -> reinterpret_cast<const void*>(handler) -> uintptr_t.
using uptr = unsigned long;
inline void copyable_mutex_on_fork_child() noexcept {}
__attribute__((noinline)) uptr pin_image_of(const void* addr) { return reinterpret_cast<uptr>(addr); }
__attribute__((noinline)) uptr register_fork_child(void (*handler)()) { return pin_image_of(reinterpret_cast<const void*>(handler)); }
uptr watch() { return register_fork_child(&copyable_mutex_on_fork_child); }
