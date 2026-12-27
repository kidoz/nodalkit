builddir := "buildDir"

# List available recipes
default:
    @just --list

# Configure the project (debug by default)
setup buildtype="debug":
    meson setup {{builddir}} --buildtype={{buildtype}}

# Reconfigure with changed options
reconfigure buildtype="debug":
    meson setup {{builddir}} --reconfigure --buildtype={{buildtype}}

# Build the project
build *args="":
    meson compile -C {{builddir}} {{args}}

# Build and run the showcase example (forwards extra args to the app)
showcase *args="":
    meson compile -C {{builddir}} showcase
    {{builddir}}/examples/showcase {{args}}

# Build and run the paper trading terminal (optional --live or --replay=FILE)
trading-terminal *args="":
    meson compile -C {{builddir}} trading_terminal
    {{builddir}}/examples/trading_terminal {{args}}

# Run all tests
test *args="":
    meson test -C {{builddir}} {{args}}

# Run a single test by name
test-one name:
    meson test -C {{builddir}} {{name}} -v

# Clean build artifacts
clean:
    meson compile -C {{builddir}} --clean

# Remove build directory entirely
distclean:
    rm -rf {{builddir}}

# Rebuild from scratch
rebuild: distclean setup build

# Format all C/C++ sources in-place
format:
    find src include tests examples -type f \( -name '*.cpp' -o -name '*.hpp' -o -name '*.h' -o -name '*.mm' \) \
        | xargs clang-format -i

# Check formatting without modifying files
format-check:
    find src include tests examples -type f \( -name '*.cpp' -o -name '*.hpp' -o -name '*.h' -o -name '*.mm' \) \
        | xargs clang-format --dry-run --Werror

# Run clang-tidy on the sources in this platform's compile database
lint:
    jq -r '.[] | if (.file | startswith("/")) then .file else .directory + "/" + .file end' \
        {{builddir}}/compile_commands.json \
        | xargs -n1 realpath | sort -u \
        | grep -E "^$PWD/(src|tests|examples)/" \
        | xargs -P "$(nproc)" -n1 clang-tidy -p {{builddir}} --extra-arg=-Wno-error=c2y-extensions --extra-arg=-Wno-unknown-warning-option

# Run clang-tidy with automatic fixes on this platform's compile database
lint-fix:
    jq -r '.[] | if (.file | startswith("/")) then .file else .directory + "/" + .file end' \
        {{builddir}}/compile_commands.json \
        | xargs -n1 realpath | sort -u \
        | grep -E "^$PWD/(src|tests|examples)/" \
        | xargs -P "$(nproc)" -n1 clang-tidy -p {{builddir}} --extra-arg=-Wno-error=c2y-extensions --extra-arg=-Wno-unknown-warning-option --fix

# Install the library
install:
    meson install -C {{builddir}}

# Generate compile_commands.json (already created by meson setup, this copies it to root)
compdb:
    cp {{builddir}}/compile_commands.json .
