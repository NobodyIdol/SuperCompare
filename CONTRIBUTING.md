# Contributing to SuperCompare

Thanks for helping. A few rules exist so the project stays useful to everyone,
including companies that cannot accept a copyleft dependency.

## Sign off every commit (DCO)

SuperCompare uses the [Developer Certificate of Origin 1.1](https://developercertificate.org/)
instead of a CLA. Every commit must carry a `Signed-off-by` trailer with your
real name and a reachable email:

```bash
git config user.name  "Your Real Name"
git config user.email "you@example.com"
git commit -s -m "feat: compare folder trees"
```

That produces:

```
Signed-off-by: Your Real Name <you@example.com>
```

By signing off you confirm you wrote the contribution or have the right to
submit it under this project's license (Apache-2.0). Do not sign off on work you
did not author. Do not use a pseudonym in the trailer; GitHub handles are fine as
commit authorship, but the trailer identifies the legal person granting the
license.

## License headers

New source files start with the license and an SPDX identifier:

```
// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0
```

Use the comment syntax of the file type. Never remove or alter an existing
copyright header or SPDX tag, including in files you rewrite.

## Third-party code and assets

This is the rule that matters most before the project grows.

- **Do not copy code you did not write** unless its license is on the accepted
  list in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Open an issue first
  if you are unsure.
- **No GPL, AGPL, SSPL, or "non-commercial" code**, and no code copied from
  Stack Overflow or similar Q&A sites (those are CC-BY-SA and cannot be
  relicensed under Apache-2.0).
- **Record every new dependency** in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)
  in the same pull request, including icons, fonts, and test fixtures.
- **Keep upstream `NOTICE` text** verbatim in [NOTICE](NOTICE) when a dependency
  ships one.
- **Read the license of an asset before you commit it.** An icon pulled from a
  "free icons" site is frequently CC-BY (attribution required) or
  non-commercial. Prefer drawing it or using an explicitly CC0/MIT set.

## Respect other products' branding

Do not copy user interface layouts, icons, string tables, or documentation from
Beyond Compare or any other commercial tool. Feature parity is fine; copying
their expression is not. Do not use another product's name or logo in our
branding, repository name, or marketing material.

## Pull requests

1. Keep changes focused; one concern per PR.
2. Add tests for behaviour changes.
3. Make sure `git log` is signed off; CI rejects unsigned commits.
4. Update [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) if you added a
   dependency.
