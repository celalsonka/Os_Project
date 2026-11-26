/*
 * shell.h — The command line: reads commands from the keyboard and runs them.
 */
#ifndef SHELL_H
#define SHELL_H

#include "boot_info.h"

_Noreturn void shell_run(const struct boot_info *bi);

#endif
