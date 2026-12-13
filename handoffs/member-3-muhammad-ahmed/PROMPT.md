# Paste this to your coding assistant — Member 3

I am Muhammad Ahmed (registration 242727), responsible for verification,
reports and the dashboard in our ALETHEIA course project. I am a beginner.
Explain each step in plain English, one action at a time. Do not pretend to
be me or change Git authorship. I will run the commands and review the
changes.

Our shared repository is:
https://github.com/ABDUL-HANNAN-code/ALETHEIA

I have a ZIP of the starter code. The ZIP is reference material; the same
starter code is already on GitHub. Help me make an **actual new contribution**
to verification/reporting, not simply commit unchanged files.

## My first small task

Add a **CSV timeline export** to `gui/report.py`, `gui/server.py` and the
report buttons in `gui/static/index.html` and `gui/static/app.js`. The CSV
should contain the case ID and custody event fields: sequence, timestamp,
actor, event, subject, detail, previous hash and hash. Use Python's `csv`
module, so commas, quotes and newlines are handled correctly. Add a
small test using a temporary case with at least two custody entries and
check the downloaded CSV content. Do not change the existing HTML and JSON
report behavior. Keep the dashboard bound to `127.0.0.1`.

Please start by showing me which files you plan to change and why. Then:

1. Guide me to accept the GitHub collaborator invitation.
2. Help me clone the repository (do not create a GitHub fork).
3. Help me set `git config user.name` to **Muhammad Ahmed** and
   `git config user.email` to an email verified on **my** GitHub account.
   Ask me for the email; do not guess it or use someone else's email.
4. Create a branch named `member3/csv-timeline`.
5. Make the smallest working change. Explain the Python and JavaScript.
6. Run `make test` in Linux/WSL and test the CSV download. Show results.
7. Let me review the diff and explain what the test proves.
8. After I approve, commit only my real changes, push my branch and guide
   me to open a pull request into `main`.

Do **not** claim the kernel write-protection patch or xv6 syscalls are
implemented; those are future work. Do not copy code from the original
VESTARA repository.

If a command fails, stop and explain the error before trying something else.
