#ifndef CAST_COMMANDS_H
#define CAST_COMMANDS_H

#include "array.h"
#include <stdbool.h>
#include <stddef.h>

bool cmd_new(const char *name, bool is_cpp, const char *target_type);
bool cmd_init(bool is_cpp, const char *target_type);
bool cmd_build(bool release, bool verbose, size_t jobs, bool offline);
bool cmd_run(bool release, bool verbose, size_t jobs, bool offline, const Array *args);
bool cmd_test(bool release, bool verbose, size_t jobs, bool offline);
bool cmd_check(bool release, bool verbose, size_t jobs, bool offline);
bool cmd_update(const char *name, bool offline);
bool cmd_add(const char *spec, const char *registry_name, bool offline);
bool cmd_remove(const char *name);
bool cmd_tree(bool offline);
bool cmd_search(const char *query, const char *registry_name, bool offline);
bool cmd_clean(bool cache_only, bool all);
bool cmd_fmt(bool check_only);
bool cmd_info(bool json);

#endif
