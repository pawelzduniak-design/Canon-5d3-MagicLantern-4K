/* put in front of uhd32.c by tools/pc_lint_formats.py: the print functions with their format attributes */
#include <stddef.h>
#include <stdint.h>
extern int snprintf(char * str, size_t n, const char * fmt, ...) __attribute__((format(printf, 3, 4)));
extern int printf(const char * fmt, ...) __attribute__((format(printf, 1, 2)));
void NotifyBox(int timeout, char * fmt, ...) __attribute__((format(printf, 2, 3)));
int bmp_printf(uint32_t fontspec, int x, int y, const char * fmt, ...) __attribute__((format(printf, 4, 5)));
