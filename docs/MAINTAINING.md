# For the maintainer

Only @MadsAndersens merges, tags versions and publishes releases. GitHub enforces that
with the three rule files in `.github/rulesets/`, once they are imported.

| Branch | What it holds |
|---|---|
| `main` | The work. Every pull request goes here |
| `production` | What players have. Only `main` is merged into it (or an [urgent fix](#an-urgent-fix)), and releases are made only from it |

## Set up once, right after the repository is public

GitHub offers these rules for free on public repositories only, so until step 2 is done nothing is protected.

1. Open the [branches page](https://github.com/MadsAndersens/tumbling-game/branches) and check that `production` is there.
   If not, press **New branch**, name it `production`, source `main`.
2. Open [Settings > Rules > Rulesets](https://github.com/MadsAndersens/tumbling-game/settings/rules). Three times:
   **New ruleset > Import a ruleset**, choose the file, check that the bypass list says *Repository admin*, press **Create**.
   The files are in `.github/rulesets/`: `protect-main.json`, `protect-production.json`, `protect-tags.json`.
3. Check it as below.
4. **Settings > Actions > General**: under approval for running fork pull request workflows, require approval for
   all external contributors. Under workflow permissions, choose read-only and do not let Actions approve pull requests.
5. **Settings > General > Releases**: turn on release immutability, so the files of a published release cannot be swapped.
6. **Settings > Advanced Security**: turn on private vulnerability reporting (`SECURITY.md` points there).
7. **Settings > Collaborators**: keep it empty. Everybody contributes from a fork. Someone with write access
   still cannot merge or tag, but could make branches and edit release texts.

**Check that it works:**

- In a private window, not signed in, open the rules of
  [main](https://github.com/MadsAndersens/tumbling-game/rules?ref=refs%2Fheads%2Fmain) and
  [production](https://github.com/MadsAndersens/tumbling-game/rules?ref=refs%2Fheads%2Fproduction). Each has to list its rules as active.
- Signed in, press the pencil on `README.md`, change a letter and press **Commit changes**. GitHub must not let you commit
  to `main`, only to a new branch. Cancel. Do the same on `production`.

What the rules do:

| | Others | You |
|---|---|---|
| Push to `main` or `production` | no | no, only through a pull request |
| Merge a pull request | no, even when it is approved | yes |
| Merge with red checks or without a review | no | possible, GitHub asks you to confirm |
| Create, move or delete a tag | no | yes |

GitHub cannot limit which branch goes into `production`. The check **into production** does that: it is red for anything
but `main` or `hotfix/...`, and for a version that is out already. Do not merge when it is red.

GitHub does not let you approve your own pull requests, so for those you use the possibility to confirm.
A program or agent that is signed in as you can do what you can: give agents their own limits.

## Reviewing a pull request

- Read what the player will notice, then play it: `git fetch origin pull/<number>/head && git checkout FETCH_HEAD`.
- Look first at changes to `.github/`, `packaging/`, `CMakeLists.txt` and scripts. Those run on your computer or in the checks.
- New files need an origin in `ASSETS.md`, and other people's files also who gave permission and for what. Unsure? Ask before you merge.

## Claude on GitHub

Write `@claude` and what you want in an issue, or in a comment on an issue or a pull request. `.github/workflows/claude.yml`
starts Claude on GitHub's computers. It answers in a comment, and for a change it pushes a branch and links to a filled-in
pull request that you open.

To switch it on:

1. Install the [Claude GitHub App](https://github.com/apps/claude) for this repository only.
2. Run `claude setup-token` on your computer. It gives a token for your Claude subscription, good for one year.
3. Save it under [Settings > Secrets and variables > Actions](https://github.com/MadsAndersens/tumbling-game/settings/secrets/actions)
   as `CLAUDE_CODE_OAUTH_TOKEN`. Never put it anywhere else.

- Only you can start it. For anybody else nothing runs. Each run counts against your Claude subscription.
- It can't merge: the rules above hold for it too.
- It reads the whole issue, also what others wrote there. Read that yourself first.
- It doesn't work on pull requests from forks.

To switch it off, delete the secret.

## Making a release

The key for updates exists: its public half is `game/src/update_key.inc`, the private half is only on the maintainer's
computer and in a backup. Never change the public half and never lose the private one, or games already out can't update
themselves any more. It reaches `production` with step 2, so do that before the very first release too.

1. Raise `VERSION` in `game/CMakeLists.txt` in a pull request and merge it into `main`.
2. Open a pull request [from `main` into `production`](https://github.com/MadsAndersens/tumbling-game/compare/production...main).
   When the checks are green, merge it with **Create a merge commit**.
3. That starts **Actions > package** on `production`, which builds and checks the four files. Download its artifacts
   `windows`, `macos` and `linux` within 14 days and unpack them into `dist/`. Start each file once. No run there?
   Start it by hand with **Run workflow**, branch `production`.
4. On your own computer: `git fetch origin && git checkout origin/production`, at the commit of that run, then
   `packaging/sign_update.sh dist`. It takes the version from there and writes `dist/update.txt`.
5. **Releases > Draft a new release**: new tag `v<version>`, target `production` (not `main`), write what changed for
   the player, attach the four files and `update.txt` under exactly these names, then **Publish release**. The links in the
   README and the "Update game" button always lead to the newest one.

## An urgent fix

When players need a fix and `main` has work in it that is not ready:

1. Make a branch `hotfix/<what>` from `production`. Put in only the fix and a raised `VERSION`.
2. Open a pull request from it into `production` and merge it. Then release as above, from step 3.
3. Right after, open a pull request [from `production` into `main`](https://github.com/MadsAndersens/tumbling-game/compare/main...production)
   and merge it with **Create a merge commit**, or the next release brings the fault back. If both raised `VERSION`, keep the higher one.
