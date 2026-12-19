#pragma once

// Product release version. Stamped by tools/release.sh into an
// annotated git tag; it is not otherwise derived from git automatically.
#ifndef CCCC_RELEASE_VERSION
#define CCCC_RELEASE_VERSION "0.38.0"
#endif

// Git describe string, passed by build.c/Makefile via -DCCCC_GIT_DESC=...
// when building inside a git checkout. Absent from release tarballs (no
// .git), so --version falls back to CCCC_RELEASE_VERSION alone.
#ifndef CCCC_GIT_DESC
#define CCCC_GIT_DESC ""
#endif
