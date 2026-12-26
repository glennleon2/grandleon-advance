# Field object movement against the SNES

`tools/checks/field_actor_diff.py` plays an oracle movie on the SNES and the port
(through `tools/checks/movie_diff.py`) and records every field object after every
update on both machines: kind (`$1100`), 12.4 position (`$1800/$1880`),
facing (`$1600`), burst countdown (`$1A01`) and whether it is shown. The SNES
side reads visibility from `$1A81`; the port keeps it in its `EventActor`
records (`EventVm + 0x4400`, 48 bytes each, `visible` at +25, `dead` at +27).

Each visit to a field scene is compared on its own. A visit starts 32 updates
after the leader first has control, since the first frames still show the
previous room's objects, and the port's frames are shifted by the offset
(within 90 updates) that best matches the SNES leader's path. For each object
the report gives the first update where it is more than 2 pixels from the
SNES and the largest difference in the visit. The SNES's unplaced `$FF00`
word and the port's zero position are treated as not shown.

```powershell
python tools/checks/field_actor_diff.py build/oracle/movies/battle-denadoro.ctm
```

```powershell
python tools/checks/field_actor_diff.py build/oracle/movies/battle-denadoro.ctm --reuse --path 091:16
```

`--reuse` analyses the saved recording (`build/field-actor-diff/<movie>/recording.pkl`)
again without replaying. `--path SCENE:OBJECT` prints one object on both
machines every update, which separates a different route from the same route
at a different time. `--scenes` limits the report.

## How to read a difference

| Pattern | Cause | Port bug? |
| --- | --- | --- |
| Same route, whole path shifted in time | Activation waits on a cutscene, dialogue or player position reached at another time | Only if the trigger itself differs |
| Same route, SNES pauses 1-3 updates between bursts | The SNES runs object scripts only while the raster is above the scanline budget (C0/5A46 reads `$213D` against `$69`); objects left over wait for the next frame | No: CPU slowdown is not reproduced |
| Different route from the same start | Movement rule | Yes |
| Position differs from update 0 | The SNES save already had the object moved; Continue reloads the room at spawn | No |

The programmed visit rule does match: op `87` stores `x+1` in `$1000/$1001`
(C0/4876), C0/59EC counts `$1001` down and re-queues the object every `$1000`
updates, and a move burst lasts `$1000` updates (C0/4FD4). Scripted movers
(C0/4F61 and its siblings, via C0/ABA2 and C0/ACFD) steer straight at their
target with no map collision; the only terrain rule is C0/AA07 ending a burst
at a tile border after its first update.

## Results (pre-Magus movies)

| Movie | Rooms | Finding |
| --- | --- | --- |
| battle-denadoro | 0x091 | Patrol routes identical; the encounter fires at the same leader position (319,430 / 319,431) with the four enemies within 7 px |
| battle-guardian | 0x0D6, 0x0D8, 0x0DD, 0x0DB | First three rooms identical. In 0x0DB the robots that drop in follow the SNES route exactly; they start ~106 updates sooner because the cutscene pause before the leader reaches (158,256) is shorter on the port |
| field-factory-switch | 0x0E4 | Security robot route identical, released 39 updates sooner after the console cutscene |
| events-proto-dome | 0x0DF | Only the save-state start positions differ |
| battle-castle-slash | 0x0A5 and the castle rooms | Same chase routes; the SNES's scanline budget pauses its 16 chasers between bursts, the port does not |
| battle-zombor | 0x087 | No enemy route differences |
