# Paste this to your coding assistant — Member 1

I am Abdul Sami Umer (registration 242757), responsible for evidence
acquisition in our ALETHEIA course project. I am a beginner. Explain each
step in plain English, one action at a time. Do not pretend to be me or
change Git authorship. I will run the commands and review the changes.

Our shared repository is:
https://github.com/ABDUL-HANNAN-code/ALETHEIA

I have a ZIP of the starter code. The ZIP is reference material; the same
starter code is already on GitHub. Help me make an **actual new contribution**
to acquisition, not simply commit unchanged files.

## My first small task

Improve `src/aletheia.c` and `src/acq_worker.c` so that acquisition records
the source identity clearly: canonical source path, source size in bytes,
and whether it is a regular file or block device. Include that metadata in
the existing `EVIDENCE_ACQUIRED` custody event. Before copying, reject a
source that is the same file as the destination (including a symlink or
hard link). Keep the existing fail-closed check for unprotected `/dev/...`
devices. Add a test under `tests/` that uses a harmless temporary regular
file (never a real disk) and checks the identity metadata and rejection.

Please start by showing me which lines you plan to change and why. Then:

1. Guide me to accept the GitHub collaborator invitation.
2. Help me clone the repository (do not create a GitHub fork).
3. Help me set `git config user.name` to **Abdul Sami Umer** and
   `git config user.email` to an email verified on **my** GitHub account.
   Ask me for the email; do not guess it or use someone else's email.
4. Create a branch named `member1/source-identity`.
5. Make the smallest working change. Explain any C code simply.
6. Run `make` and `make test` in Linux/WSL. Show the actual results.
7. Let me review the diff and explain what the test proves.
8. After I approve, commit only my real changes, push my branch and guide
   me to open a pull request into `main`.

Do **not** claim the kernel write-protection patch or xv6 syscalls are
implemented; those are future work. Do not copy code from the original
VESTARA repository.

If a command fails, stop and explain the error before trying something else.
