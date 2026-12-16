/*
 * Developer console on the debug UART (UART4, 115200 8N1).
 *
 * One command per line. Every reply line starts with "GTS2:CON:" and the
 * reply ends with "GTS2:CON:OK" or "GTS2:CON:ERR <reason>", so tools and
 * tests can drive the watch line by line (docs/OS.md lists the commands).
 * Modules add their own commands with console_register().
 */
#ifndef GTS2_OS_CONSOLE_H
#define GTS2_OS_CONSOLE_H

/* Returns 0 for OK; a negative value prints ERR with the message set by
 * console_error() (or "failed"). argv[0] is the command name. */
typedef int (*console_fn_t)(int argc, char **argv);

void console_register(const char *name, const char *help, console_fn_t fn);
void console_reply(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void console_error(const char *msg);
/* Runs one command line (also used by tests on the host). */
void console_execute(char *line);
void console_task(void *arg);
void console_init(void);

#endif
