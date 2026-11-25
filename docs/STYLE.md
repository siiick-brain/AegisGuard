# Repository style

Write for a contributor who needs to run the project or safely change it.
Lead with the behavior, the evidence and the limits. Use sentence case
headings and ISO dates such as 2026-11-25.

Use commas for lists. Omit the comma before the final and. Use a period to
separate full clauses. Keep punctuation in quoted code and command output
as written.

Use comments for invariants, units, protocol details and security decisions.
Preserve existing license headers. Keep comments out of code whose purpose is
clear from its names and control flow.

Run `scripts/check-style.ps1 -Staged` before committing. Fix every reported
failure. Use `.style-allow` for documented exceptions by path and line.
