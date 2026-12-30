# SegaSonic on the PlayStation

The plan is `PLAN.md`, what is done `docs/ps1/STATUS.md`, the commands are at the top of the `Makefile`.

## Regression tests

`docs/ps1/REGRESSIONS.md` lists every problem found so far (REG-nnn): cause, fix, and the test that looks for it.

```sh
make test-fast                                   # this computer only, about a minute
make test-full                                   # and the emulators, about 6 minutes
python3 tools/ps1/regress.py full -k REG-031     # one entry
python3 tools/ps1/prove_regress.py REG-031       # its problem put back in a copy: the test has to fail
```

- Before changing a part of the program, read its entries in the list. Six problems came back once already, each time through a change elsewhere.
- Run `make test-fast` before every commit, and `make test-full` before saying that a feature is done.
  On this computer `.git/hooks/pre-commit` runs it by itself and stops the commit when a test fails (a clone does not have the hook).
- Every new problem gets an entry and a test in the same commit as its fix. The test has to fail before the fix and pass after it; put the problem
  in `tests/ps1/regress/breaks.py`, so that this can be shown again.
- Never edit, weaken, skip or delete a test, or change a stored number, to get a pass without asking the user.
- `KNOWN` is a problem that is listed as open or accepted, no worse than it was. `SKIPPED` is never a pass: say it in the report.
- What only a person or a console can check is in `docs/ps1/REGRESSION_MANUAL.md`.
