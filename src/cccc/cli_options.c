/*
 CCCC: Comprehensiev C Compensation Compiler

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#include "config.h"

const char *const cccc_optstring =
    "0123haI:L:D:U:o:cdvgPEXSjJVCl:W:e:O::bTmpn:sAwx:f:";

const struct option cccc_long_options[] = {
    {"help", no_argument, 0, 'h'},
    {"out", required_argument, 0, 'o'},
    {"disassemble", no_argument, 0, 'd'},
    {"verbose", no_argument, 0, 'v'},
    {"ast", no_argument, 0, 'a'},
    {"print-tokens", no_argument, 0, 'p'},
    {"preprocess", no_argument, 0, 'E'},
    {"dump-expanded", no_argument, 0, 'm'},
    {"no-preprocess", no_argument, 0, 'X'},
    {"assembly", no_argument, 0, 'S'},
    {"no-stdlib", no_argument, 0, 1163},
    {"json", no_argument, 0, 'j'},
    {"ffi-decls", no_argument, 0, 'J'},
    {"compile", no_argument, 0, 'c'},
    {"lowered", no_argument, 0, 1161},
    {"debug-info", no_argument, 0, 'g'},
    {"debug", no_argument, 0, 1162},
    {"deps-file", required_argument, 0, 1124},
    {"safety", required_argument, 0, 1012},
    {"no-vm-heap", no_argument, 0, 'V'},
    {"keep-comments", no_argument, 0, 'C'},
    {"no-comptime", no_argument, 0, 1165},
    {"plugin", required_argument, 0, 1168},
    {"plugin-opt", required_argument, 0, 1169},
    {"thread-safety", no_argument, 0, 'T'},
    {"include-path", required_argument, 0, 'I'},
    {"library-path", required_argument, 0, 'L'},
    {"library", required_argument, 0, 'l'},
    {"link-arg", required_argument, 0, 1136},
    {"define", required_argument, 0, 'D'},
    {"undef", required_argument, 0, 'U'},
    {"url-cache-dir", required_argument, 0, 1008},
    {"url-cache-clear", no_argument, 0, 1009},
    {"url-timeout", required_argument, 0, 1010},
    {"url-max-size", required_argument, 0, 1011},
    {"allow-url", no_argument, 0, 1146},
    {"sandbox", no_argument, 0, 1147},
    {"sandbox-read", required_argument, 0, 1149},
    {"sandbox-exec", required_argument, 0, 1150},
    {"max-errors", required_argument, 0, 'n'},
    {"no-warnings", no_argument, 0, 'w'},
    {"Werror", no_argument, 0, 1164},
    {"embed-limit", required_argument, 0, 1048},
    {"embed-hard-limit", no_argument, 0, 1060},
    {"optimize", optional_argument, 0, 'O'},
    {"macro-recursion-limit", required_argument, 0, 1115},
    {"strip", no_argument, 0, 's'},
    {"std", required_argument, 0, 1166},
    {"ffi-allow", required_argument, 0, 1052},
    {"ffi-deny", required_argument, 0, 1053},
    {"disable-ffi", no_argument, 0, 1134},
    {"comptime-allow", required_argument, 0, 1141},
    {"ffi-errors-fatal", no_argument, 0, 1055},
    {"ffi-type-checking", no_argument, 0, 1024},
    {"vm-profile", no_argument, 0, 1056},
    {"entry", required_argument, 0, 'e'},
    {"asm-passthru", no_argument, 0, 'A'},
    {"native", no_argument, 0, 1160},
    {"test", required_argument, 0, 1061},
    {"test-suite", required_argument, 0, 1062},
    {"list-tests", no_argument, 0, 1063},
    {"fail-fast", no_argument, 0, 1064},
    {"test-timeout", required_argument, 0, 1065},
    {"test-format", required_argument, 0, 1066},
    {"no-emit-tests", no_argument, 0, 1125}, // #1272
    {"no-debug-on-crash", no_argument, 0, 1071},
    {"build", no_argument, 0, 'b'},
    {"build-entry", required_argument, 0, 1074},
    {"build-out-dir", required_argument, 0, 1075},
    {"build-dry-run", no_argument, 0, 1076},
    {"build-target", required_argument, 0, 1077},
    {"build-tool-allow", required_argument, 0, 1082},
    {"build-jobs", required_argument, 0, 1083},
    {"build-keep-going", no_argument, 0, 1084},
    {"build-quiet", no_argument, 0, 1085},
    {"build-verbose", no_argument, 0, 1086},
    {"build-list-targets", no_argument, 0, 1087},
    {"build-profile", required_argument, 0, 1088},
    {"build-triple", required_argument, 0, 1089},
    {"build-cc", required_argument, 0, 1090},
    {"build-cache", optional_argument, 0, 1091},
    {"build-option", required_argument, 0, 1092},
    {"build-install", no_argument, 0, 1093},
    {"watch", no_argument, 0, 1128},
    {"watch-path", required_argument, 0, 1129},
    {"watch-ignore", required_argument, 0, 1130},
    {"watch-debounce", required_argument, 0, 1131},
    {"watch-clear", no_argument, 0, 1132},
    {"watch-restart", no_argument, 0, 1133},
    {"test-run", optional_argument, 0, 1121},
    {"prelude", required_argument, 0, 1152},
    {"prelude-std", required_argument, 0, 1153},
    // System-header mode
    {"trap-fp-divzero", no_argument, 0, 1116},
    {"version", no_argument, 0, 1118},
    {"no-config", no_argument, 0, 1142},
    {"show-config", no_argument, 0, 1143},
    {"trust", optional_argument, 0, 1144},
    {"untrust", optional_argument, 0, 1145},
    {"trust-hash", optional_argument, 0, 1148},
    {0, 0, 0, 0}};
