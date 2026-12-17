// TU 1: no IOv2 header, its static object is initialized first and calls into TU 2.
void log_line(const char*);
struct early { early() { log_line("early"); } } g_early;
