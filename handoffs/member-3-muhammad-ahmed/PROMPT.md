# Paste this to your coding assistant — Muhammad Ahmed (Member 3)

I am Muhammad Ahmed (registration 242727). Our team reassigned my first
task to **acquisition/source identity**. I am a beginner. Explain each
step in plain English, one action at a time. I will run commands, review
the result and ask questions before committing. Do not pretend to be me
or change Git authorship.

Our shared repository is:
https://github.com/ABDUL-HANNAN-code/ALETHEIA

The starter code is already on GitHub. My ZIP is a reference copy; help
me make a **new change**, not re-upload unchanged files.

## My task: source identity

Improve `src/aletheia.c` so the acquisition custody event records the
source's canonical path, size in bytes, and type (regular file or block
device). If appropriate, adjust `src/acq_worker.c`. Before copying,
reject a source that resolves to the destination (including a symlink
or hard link). Keep the current fail-closed protection check for `/dev/...`
devices. Add an automated test under `tests/` using a harmless temporary
regular file, **never a real disk**.

Guide me through these steps:

1. Accept the GitHub collaborator invitation from Abdul Hannan.
2. Clone the repository (do **not** create a fork).
3. Set `git config user.name` to `Muhammad Ahmed` and
   `git config user.email` to an address verified on **my** GitHub account.
   Ask me for that email; never guess it or use another member's.
4. Create a branch named `member3/source-identity`.
5. Show me your proposed changes before editing; explain the C code in
   simple language.
6. Run `make` and `make test` in Linux/WSL; show actual results. Stop and
   explain any failure.
7. Let me inspect the diff. After I approve, commit **only my new work**,
   push my branch and help me open a pull request into `main`.

Do not claim the kernel patch or xv6 syscalls work; they are not implemented.
Do not copy code from the original VESTARA repository.
