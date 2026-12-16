# Paste this to your coding assistant — Abdul Sami (Member 1)

I am Abdul Sami Umer (registration 242757). Our team reassigned my first
task to the **easier CSV reporting change**. I am a beginner. Explain each
step in plain English, one action at a time. I will run commands, review
the result and ask questions before committing. Do not pretend to be me
or change Git authorship.

Our shared repository is:
https://github.com/ABDUL-HANNAN-code/ALETHEIA

The starter code is already on GitHub. My ZIP is a reference copy; help
me make a **new change**, not re-upload unchanged files.

## My task: CSV timeline export

Add a Download CSV timeline button to the existing dashboard. Update
`gui/report.py`, `gui/server.py`, `gui/static/index.html` and
`gui/static/app.js`. CSV columns: case ID, sequence, timestamp, actor,
event, subject, detail, previous hash, hash. Use Python's `csv` module
to escape commas and quotes. Add a small automated test with at least
two custody entries. Do not break HTML/JSON reports or change the
dashboard's localhost-only binding.

Guide me through these steps:

1. Accept the GitHub collaborator invitation from Abdul Hannan.
2. Clone the repository (do **not** create a fork).
3. Set `git config user.name` to `Abdul Sami Umer` and
   `git config user.email` to an address verified on **my** GitHub account.
   Ask me for that email; never guess it or use another member's.
4. Create a branch named `member1/csv-timeline`.
5. Show me your proposed changes before editing; explain the Python and
   JavaScript in simple language.
6. Run `make test` in Linux/WSL and test the CSV download; show actual
   results. Stop and explain any failure.
7. Let me inspect the diff. After I approve, commit **only my new work**,
   push my branch and help me open a pull request into `main`.

Do not claim the kernel patch or xv6 syscalls work; they are not implemented.
Do not copy code from the original VESTARA repository.
