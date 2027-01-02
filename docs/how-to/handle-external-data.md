# Handle external data and diagnostic files

NodalKit delivers platform events and provides file and diagnostic APIs.
The application decides which resources a user can open, overwrite, execute
or share. Keep those decisions explicit at each entry point.

## Open files and accept drops

1. Treat paths, text and types from a dialog, clipboard, drop or command
   line as input. A filename extension or MIME type is a hint. Check the
   actual format, size and item count before expensive decoding.
2. Apply the same file policy to every entry point. For an application
   limited to a workspace, enforce the boundary when opening the file.
   Handle missing, replaced and inaccessible files as ordinary failures.
3. Keep the current document intact until loading succeeds. Ask the user
   before discarding unsaved changes. Display a concise error without
   exposing unrelated path or document details.
4. Copy data needed by asynchronous work before its event or view expires.
   Send the result back through a task poster and check that the receiving
   document is still current.

See [Receive external files and text](receive-file-drops.md) for the formats
and limits of the Wayland adapter.

## Start a child process

Choose the executable in application code. Pass user input as separate
arguments, preserve argument boundaries and handle leading option characters
according to the target tool's interface. Avoid constructing a shell command
from clipboard text, dropped paths or application settings. Keep secrets
out of process arguments, task labels and logs. See the [process launch
example](launch-external-processes.md) for worker and cancellation handling.

## Collect diagnostics

Use `WindowInspector::save_support_bundle()` with a fresh directory in an
application-controlled location. Check its result before offering the folder
for sharing. A failed operation may leave a partial directory. Start a new
export in a new directory. Inspect the files before sharing and apply the
application's retention policy to local copies.

The support export keeps structure and timings. Full debug captures can
include window titles, hidden editor contents, task labels and pixels.
Keep them separate from support exports. Secure text entry masks presentation
and limits what input methods receive. The application still owns the
underlying value. See [Export a support bundle](export-a-support-bundle.md).

## Update dependencies

For an SDK upgrade, record the upstream release, exact revision and expected
archive checksum together. A tag archive and a commit archive can have
different hashes even when they describe the same tree. Verify the exact
archive named by the wrap. Review license notices and transitive dependencies
before packaging. Keep a working previous version available for
[rollback](upgrade-the-sdk.md).

For a vendored build, populate the Meson cache from the reviewed wraps, then
configure with `--wrap-mode=nodownload` to check that builds can run without
additional downloads. A NodalKit subproject supplies the library. Standalone
tests can also use the Catch2 wrap.
