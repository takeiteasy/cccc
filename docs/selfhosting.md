# Self-Hosting

Building cccc with itself is not available on `lean`. The self-hosting build compiled cccc's own sources against the host's real system headers, which `lean` no longer reads; it returns once the bundled C23 header set is complete enough to compile cccc.
