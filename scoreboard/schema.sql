-- One row per pass sent in. player: a hash of a random number the game made up, nothing about the person.
CREATE TABLE IF NOT EXISTS passes (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  player TEXT NOT NULL,
  word1 INTEGER NOT NULL, word2 INTEGER NOT NULL, number INTEGER NOT NULL,  -- the nickname (game/src/board.cpp has the words)
  version TEXT NOT NULL,             -- of the game
  level INTEGER NOT NULL,            -- 0 Easy, 1 Medium, 2 Hard
  keys TEXT NOT NULL,                -- the key presses (keyLogText in game/src/game.cpp)
  sent INTEGER NOT NULL,             -- s since 1970
  state INTEGER NOT NULL DEFAULT 0,  -- 0 waiting, 1 on the board, 2 refused
  why TEXT NOT NULL DEFAULT '',
  total INTEGER NOT NULL DEFAULT 0, d INTEGER NOT NULL DEFAULT 0, e INTEGER NOT NULL DEFAULT 0,  -- hundredths
  skills TEXT NOT NULL DEFAULT ''
);
CREATE INDEX IF NOT EXISTS board ON passes (state, level, total DESC, id);
CREATE INDEX IF NOT EXISTS players ON passes (player, sent);
