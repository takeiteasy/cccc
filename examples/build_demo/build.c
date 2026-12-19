// Build script for the demo project. Run with:
//
//     cccc build examples/build_demo/build.c
//
// It declares three native targets — a static library, a dynamic library, and
// an executable that links against both — and builds them with the system
// toolchain. With no @build factories, `main` is the build script.
//
// Also demonstrates:
//   - AddSourcesGlob / ExcludeSource
//   - AddSourceStr
//   - HaveTool / PkgConfig
//   - RunCustom / DependsOn

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    const char *inc = "examples/build_demo/include";

    // --- core static library ---
    BuildTarget *core = StaticLib(ctx, "core");
    // Use glob to pick up all sources under src/lib/
    AddSourcesGlob(core, "examples/build_demo/src/lib/*.c");
    AddInclude(core, inc);

    // --- greet dynamic library ---
    BuildTarget *greet = DynamicLib(ctx, "greet");
    // Glob the whole src/ directory then exclude main.c
    AddSourcesGlob(greet, "examples/build_demo/src/*.c");
    ExcludeSource(greet, "examples/build_demo/src/main.c");
    AddInclude(greet, inc);

    // --- optional: a generated source via AddSourceStr ---
    // (Writes examples/build_demo/src/version.c under <out_dir>/gen/)
    AddSourceStr(core, "version.c",
                 "const char *build_version(void) { return \"demo\"; }\n");

    // --- optional: probe for zlib and use it if available ---
    // if (HaveTool(ctx, "pkg-config") && PkgConfig(greet, "zlib") == 0)
    //     AddDefine(greet, "HAVE_ZLIB", NULL);

    // --- custom codegen step ---
    // Runs before the core library is compiled (DependsOn = ordering only).
    BuildTarget *gen =
        RunCustom(ctx, "gen-headers",
                  "echo '/* generated */' > examples/build_demo/include/gen.h");
    DependsOn(core,
              gen); // core waits for gen-headers; no -lgen-headers linker flag

    // --- main executable ---
    BuildTarget *app = Executable(ctx, "app");
    AddSource(app, "examples/build_demo/src/main.c");
    AddInclude(app, inc);
    AddDefine(app, "GREET_DEFAULT", "\"build mode\"");
    LinkWith(app, core);
    LinkWith(app, greet);

    return BuildDefault(ctx);
}
