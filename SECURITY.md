# Security Policy

## Supported versions

Cast is beta software. Only the latest version receives security fixes.

| Version | Supported |
| --- | --- |
| Latest beta / `main` | Yes |
| Older versions | No |

## Reporting a vulnerability

Please do not open a public issue for security problems. Report privately
through GitHub Security Advisories:
[Report a vulnerability](https://github.com/farhaanaliii/cast/security/advisories/new).

Include the Cast version (`cast --version`), your operating system, steps to
reproduce, and the impact you believe the issue has. You will get a response as
soon as a maintainer can look at it, and fixes ship in the next release with
credit to the reporter unless you ask otherwise.

## Security design notes

- Cast never runs build scripts from dependencies. A dependency only compiles
  the sources its recipe or native manifest names.
- Cast stores no credentials and reads none. Git operations use system `git`
  non-interactively, and credential-bearing URLs are rejected so tokens never
  land in manifests, lockfiles, or logs.
- Lockfiles pin exact dependency commits and recipe hashes, and builds verify
  both before compiling.
