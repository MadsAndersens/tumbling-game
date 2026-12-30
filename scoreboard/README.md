# The online scoreboard

Players can send their best free-play passes and see everybody's, in the game under **Scoreboard**.

1. The game sends the **keys** of a pass, never a score (`game/src/board.*`).
2. The **service** (`worker.js`, a Cloudflare Worker with a D1 database, `schema.sql`) keeps it as waiting.
3. Every quarter of an hour a **GitHub job** (`.github/workflows/scoreboard.yml`, `check.py`) plays the waiting passes again
   with `score_check` (`game/tools/`), built from the release they were done in, and tells the service the score. Only then
   a pass is on the board. GitHub starts such jobs late at busy times.

## What it holds against cheating, and what not

- A made-up score is impossible: the score comes from the job. Falls and unreleased versions are refused.
- Somebody else's pass sent again is refused, also when it is moved a little (`is_copy`).
- A program that presses the keys perfectly, or a changed game that runs slowly while its player presses them, looks like a very good player. Remove such
  a pass by hand: Cloudflare dashboard > D1 > scoreboard > Console, `DELETE FROM passes WHERE id = ...`.

The game is open source, so there is no secret in it, and none would help.

## What is kept about players

A nickname out of our own lists of words, a hash of a random number the game made up (so that only this player can delete
the pass), the keys, difficulty, game version and time. No account, no email, no free text. Cloudflare sees the address
a request comes from; the service uses it to count requests per minute and does not store it. A refused pass is deleted
after a week, everything else when the player deletes it, or when it is no longer among the best 500 of its level.

## Putting it online (the maintainer, once)

1. Make a free account at [dash.cloudflare.com](https://dash.cloudflare.com/sign-up). Open **Workers & Pages** once: it asks for a
   name for your `workers.dev` address. Everybody can see that name.
2. Copy the **Account ID** shown there.
3. **My Profile > API Tokens > Create Token**, template **Edit Cloudflare Workers**. Add the permission **Account > D1 > Edit**,
   choose your account, and create it.
4. On GitHub, **Settings > Secrets and variables > Actions**, add three repository secrets: `CLOUDFLARE_API_TOKEN` (step 3),
   `CLOUDFLARE_ACCOUNT_ID` (step 2) and `SCOREBOARD_KEY` (a long random text you make up, at least 32 characters without spaces).
5. **Actions > scoreboard deploy > Run workflow** on `main`. Its last lines show the address, `https://open-power-tumbler.<name>.workers.dev`.
6. In the same settings, tab **Variables**, add `SCOREBOARD_URL` with that address. From now on the job judges.
7. Put the address into `TUMBLE_SCOREBOARD_URL` in `game/CMakeLists.txt`. The next release has the scoreboard.

A change to `worker.js` is online after step 5 again. Never change the order of the words in `game/src/board.cpp`, or the address:
games already out use them. GitHub switches timed jobs off when nothing happens in the repository for 60 days; the page of
the job has the button that turns it on again.

The free plan allows 100,000 requests a day; beyond that the scoreboard is closed until midnight UTC and costs nothing.

## Trying it on your own computer

```bash
cd scoreboard
echo 'CHECK_KEY = "0123456789abcdef0123456789abcdef"' > .dev.vars
npx wrangler@4.177.0 d1 execute scoreboard --local --file schema.sql
npx wrangler@4.177.0 dev --port 8799                     # leave it running

# in another terminal, from the repository root
cmake --build build --target score_check
TUMBLE_CHECKER=build/score_check python3 scoreboard/test.py    # on an empty database: rm -r scoreboard/.wrangler
TUMBLE_SCOREBOARD=http://127.0.0.1:8799 ./build/tumbling_game
```
