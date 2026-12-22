"""Remove host-specific paths from compiler macros and debug records."""
from pathlib import Path

Import("env")

# Apply to framework sources and libraries as well as application code.
# Longest path takes precedence when a checkout lives under the home folder.
replacements = [
    (Path.home(), "toolchain"),
    (Path(env.subst("$PROJECT_DIR")), "project"),
    (Path(env.subst("$PROJECT_PACKAGES_DIR")), "packages"),
    (Path(env.subst("$PROJECT_LIBDEPS_DIR")), "libraries"),
]
for path, name in sorted(replacements, key=lambda item: len(str(item[0]))):
    if path.is_absolute():
        env.Append(CCFLAGS=["-ffile-prefix-map=" + str(path) + "=" + name])
