#ifndef CAST_MAIN_INTERNAL_H
#define CAST_MAIN_INTERNAL_H

/* Shared between main.c (argument parsing and dispatch) and
 * main_help.c (version and help text). */
void cast_print_version(void);
void cast_print_main_help(void);
void cast_print_command_help(const char *cmd);

#endif
