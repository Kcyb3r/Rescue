# Security Policy

## Reporting a Vulnerability

RESCUE is a memory-management daemon that can send `SIGSTOP`, `SIGTERM`, and
`SIGKILL` to running processes, so security issues are taken seriously.

Please **do not** open a public GitHub issue for security vulnerabilities.
Instead, report them privately by emailing the maintainer (see repository
owner profile) or by opening a [private advisory](https://github.com/Kcyb3r/Rescue/security/advisories/new).

Include as much of the following as possible:

- The affected version / commit
- A minimal reproduction (config, command line, observed behavior)
- Whether the issue is exploitable locally, remotely, or only by the same user
- Impact and suggested fix, if known

## Scope

The following are in scope for security review:

- Local privilege considerations of the action engine (`src/action.c`)
- UNIX-socket IPC (`src/socket_server.c`) — confidentiality, integrity,
  availability, and access control of `/tmp/rescue.sock`
- Config-driven inputs that reach unsafe operations (division, signal
  delivery, process selection)
- Logging / audit file handling (`src/log.c`, `src/action.c`)

## Known risks

- The daemon runs with the privileges of the invoking user and can send
  signals to processes of that user.
- The socket is permission-restricted (`0700`) but has no peer-identity
  (SO_PEERCRED) verification.
- Config values are not fully validated; invalid values can cause abnormal
  termination.

## Supported Versions

The `main` branch is the supported development line. Patch the latest commit
and report back — coordinated disclosure within 90 days is appreciated.

## Security-related configuration

- Restrict access to `rescue.toml` and the log directory
  (`~/.local/share/rescue/`).
- Do not run RESCUE with elevated privileges (`sudo`) unless the process
  lists in `rescue.toml` are deliberately global.
