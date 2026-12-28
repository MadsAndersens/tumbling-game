# For the maintainer

Only @MadsAndersens merges into `main`, tags versions and publishes releases. GitHub enforces that
with the two rule files in `.github/rulesets/`, once they are imported.

## Set up once, right after the repository is public

GitHub offers these rules for free on public repositories only.

1. **Settings > Rules > Rulesets > New ruleset > Import a ruleset**: import `protect-main.json`, then
   `protect-tags.json`. Check on each page that the bypass list says *Repository admin*, then **Create**.
2. **Settings > Actions > General**: under approval for running fork pull request workflows, require approval for
   all external contributors. Under workflow permissions, choose read-only and do not let Actions approve pull requests.
3. **Settings > General > Releases**: turn on release immutability, so the files of a published release cannot be swapped.
4. **Settings > Advanced Security**: turn on private vulnerability reporting (`SECURITY.md` points there).
5. **Settings > Collaborators**: keep it empty. Everybody contributes from a fork. Someone with write access
   still cannot merge or tag, but could make branches and edit release texts.

What the rules do:

| | Others | You |
|---|---|---|
| Push to `main` | no | no, only through a pull request |
| Merge a pull request | no, even when it is approved | yes |
| Merge with red checks or without a review | no | possible, GitHub asks you to confirm |
| Create, move or delete a tag | no | yes |

GitHub does not let you approve your own pull requests, so for those you use that last possibility.
A program or agent that is signed in as you can do what you can: give agents their own limits.

## Reviewing a pull request

- Read what the player will notice, then play it: `git fetch origin pull/<number>/head && git checkout FETCH_HEAD`.
- Look first at changes to `.github/`, `packaging/`, `CMakeLists.txt` and scripts. Those run on your computer or in the checks.
- New files need an origin in `ASSETS.md`, and other people's files also who gave permission and for what. Unsure? Ask before you merge.

## Making a release

Once, before the very first one: run `packaging/sign_update.sh key` on your own computer, merge the changed
`game/src/update_key.inc` and keep a copy of the private key somewhere safe. A game released without it can
never update itself.

1. Raise `VERSION` in `game/CMakeLists.txt` in a pull request and merge it.
2. Make the four files from that `main`: **Actions > package > Run workflow**, or by hand as in
   [packaging/README.md](../packaging/README.md). Start each one once.
3. Put them in `dist/` and run `packaging/sign_update.sh dist` on your own computer. It writes `dist/update.txt`.
4. **Releases > Draft a new release**: new tag `v<version>` on `main`, write what changed for the player,
   attach the four files and `update.txt` under exactly these names, then **Publish release**. The links in the
   README and the "Update game" button always lead to the newest one.
