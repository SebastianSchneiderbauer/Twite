# Twite

Twite is a TrenchBroom fork with integrated texture editing.

- Read `docs/PLAN.md` for the goals, architecture, working rules and milestones.
- Follow `AGENTS.md` for build, tests, code style and commit prefixes.

## Rules that are easy to break

- Rename what users see, not the code: keep the `tb` namespace, the `Tb...Lib` names and the file headers.
- Never rename the `_tb_` keys in map files.
- Put new code in new files where possible, and keep edits to upstream files small.
- Never copy from Aseprite or from LibreSprite's `app` and `filters` folders.
- Never open issues or pull requests on the TrenchBroom repository without asking first.

## Commits

Commit regularly in small steps, not only at milestones. No co-author lines and no AI attribution.
