#ifndef CCCC_HELP_H
#define CCCC_HELP_H

// Prints the usage text for one command: `sub` is main.c's Subcommand value
// (0 for a bare cccc). Only the options that command takes are listed.
void cccc_print_help(const char *argv0, int sub);

#endif
