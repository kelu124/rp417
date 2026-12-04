// rp417 supervisor — E29–E33 link test commands (links.c)
#pragma once
#include <stdbool.h>
void links_help(void);
bool links_cmd(char *cmd, char *a1, char *a2, char *a3);   // true if the command was handled
