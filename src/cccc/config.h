#ifndef CCCC_CONFIG_H
#define CCCC_CONFIG_H

#include <getopt.h>

// The command-line option table, shared by main() and the config loader.
extern const struct option cccc_long_options[];
extern const char *const   cccc_optstring;

// The -fNAME flags: -fms-extensions, -fno-comptime, ...
struct cccc_f_flag {
    const char *name;
    int         code;
};
extern const struct cccc_f_flag cccc_f_flags[];

// The dispatch code of -fNAME, or 0 when there is no such flag.
int cccc_f_flag_code(const char *name);

// Whether an option may appear in a config file.
typedef enum {
    CFG_FREE,  // applies from any config
    CFG_TRUST, // widens what runs or where cccc writes; local files need trust
    CFG_CLI_ONLY,  // modes and actions; never read from a config
    CFG_USER_ONLY, // the user's own config and the command line, not a project
} CfgClass;

// Class of a config key (a long option name or a short option letter), or -1
// when the key has no class.
int cccc_config_class(const char *key);

// True when `word` names a subcommand (run, compile, ...); a project command
// may not take its name.
bool cccc_is_subcommand(const char *word);

// True when the option word (`-I`, `--out`) takes its value as the next word.
bool cccc_option_takes_value(const char *w);

// The config's `command` key (compile, run or debug), or NULL when none
// applies; valid after cccc_config_expand.
const char *cccc_config_default_command(void);

// How many options the last cccc_config_expand spliced in ahead of the command
// line. A project command's words count as command line.
int cccc_config_option_count(void);

// The user config directory (malloc'd), or NULL when there is no home.
char *cccc_config_dir(void);

// Returns a fresh argv holding the global config's options, the trusted
// project config's options, then the command line. Updates *argc. Exits on a
// config error and for --trust, --untrust and --show-config. `no_config` skips
// the files as --no-config does (the build subcommand passes it).
const char **cccc_config_expand(int *argc, const char **argv, bool no_config);

#endif
