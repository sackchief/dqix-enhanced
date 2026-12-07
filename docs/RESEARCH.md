# Research mode and the tracing tools

The tools for studying the game's code, on the way to a decompilation: each
of the game's functions understood and rewritten as readable C, swapped in one
at a time and checked against the recompiled original.

## Sessions from players

With research mode on (*Help > Research mode*, asked once), the game sends
each play session to the relay when it closes (`runtime/research.c`,
`relay_research_send` in `runtime/relay.c`, `/research` in
`tools/relay/worker.js`). A session is a zip:

| file | what |
|---|---|
| `input.txt` | every button and touch since launch (the analog stick's walking and camera are in it: `input.c` turns them into touches and buttons) |
| `boot.sav`, `now.sav` | the save at launch and at exit, names replaced (`research_scrub`) |
| `settings.txt` | the settings a replay needs (mode, language, layout...) |
| `coverage.txt` | every function that ran: CPU, address, times, first and last frame, name |
| `info.txt` | version, frames, the clock |

Not sent: sessions under 3 minutes, with cheats or a startup option on, or
with friends (those can't be replayed exactly). What couldn't be sent at exit
(15 s at most) goes at the next start, if it's the same version.

On the relay the sessions are kept in a Durable Object's SQLite (4.5 GB at
most; the oldest go first, and sessions of versions older than the 6 newest).
`tools/relay/deploy-relay.bat` makes the download key once
(`tools/relay/research-key.txt`, never committed).

- **Download them** (Windows): `tools/research/fetch-research.bat` puts the
  new ones in `research-sessions/` (never committed).
  `tools/research/schedule-fetch-research.bat` makes Windows do it every day
  by itself (4 am, or when the PC is next on; `... remove` stops it). Each
  run adds a line to `research-sessions/fetch-log.txt`. The relay drops the
  oldest sessions when its storage is full, so the downloaded copies are the
  permanent ones.
- **Replay one:** `tools/research/replay.sh <session.zip> <game folder>`
  (a built game: `dqix`, `data/dqix.nds`, `data/code`). It says whether it
  reproduced: the same functions ran and the save at the end is the same.
  (The names were replaced, so they're drawn with other letters: functions
  that run all the time, like interrupts, can run a few more or fewer times.
  From the unchanged save a replay is exact, call for call.) Add any of the
  variables below to trace it.

## Tracing (any build)

| variable | what |
|---|---|
| `DQIX_COVER=file` | at exit: every function that ran, in the order they first ran |
| `DQIX_PROF=from,to` | the functions entered most often between those frames (`DQIX_PROF_TOP=n`) |
| `DQIX_TRACEFN=addr,count[,from]` | when that function is entered: its registers, the bytes at r1, the functions before it |
| `DQIX_TRACESTR=addr:rN,...` | when that function is entered: the text its argument points to |
| `DQIX_WATCH=addr[,len]` | every write to that word (or those bytes), with the function writing (`DQIX_WATCHN=n`, `DQIX_WATCHREGS`) |
| `DQIX_WATCHREAD=addr[,len]` | every read of those bytes |

`tools/research/tracediff.py a.txt b.txt` compares two coverage files: what
ran only in one, and what ran far more often in one. The same replay twice,
once with one thing done differently (talking to someone, entering a town),
and what only ran in that one is the code for it.
