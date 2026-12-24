# Model catalog

Every character model, the game's own and those of every importer, has one **permanent ID**, the same for every player
and in every version. The game's own numbers cannot do that: an imported model's number depends on what else is
imported and in what order. The IDs are for things that leave one PC: the BioRand website, run settings, later co-op
and saves. **Today nothing in the game selects a model by it.**

- `pc/src/host/catalog_models.inc`: the table. Our own names and IDs only, nothing of a disc.
- `pc/src/host/catalog.h`, `catalog.c`: lookups. `catalog_find("umbrella/jill-stars")` gives the row, `catalog_chr(row)` the
  game's number for it now (-1: not imported here), `catalog_of_chr(chr)` the way back.
- `recvx-model-catalog` (built with the tests): prints the catalog as JSON for the website; `--list` prints the frozen list.
- `pc/tests/model_catalog.txt`: the frozen list.

## The ID

`<source>/<name>`: `cvx/hunter`, `umbrella/jill-stars`, `darkside/leon-3`, `dreamcast/steve`, `outbreak2/kevin-1`.

- `a-z`, `0-9` and `-`, at most 43 characters in all.
- The source is where the model comes from: `cvx` (this game, always there) or the import it needs. The same person in two
  games has two IDs and one *character* (`chris`), so "any Chris" is possible without guessing from names.
- The name says who or what it is, then the costume. Without a known name for the costume it is a number; an unnamed person
  has the file's name (`outbreak2/npc-n72`).
- Every row also has a permanent *number* (1, 2, 3, ...), for places too small for a text, such as a word in a save.

**The ID, the number and the disc key of a released row never change, and are never used for another model.** Not even when
the name turns out wrong: the displayed name (character, costume) and the tags may be corrected, the ID stays.

## JSON

`catalogVersion`, `sources` (`import`: needs an import), `characters` (`person`: one being; else a kind such as zombies) and
`models`: `id`, `number`, `name` (to show), `source`, `character`, `costume`, `tags`:

| Tag | Meaning |
|---|---|
| `human`, `zombie`, `monster` | what it is; exactly one of them |
| `voice` | its character has voice lines of its own |
| `own-motion` | no human skeleton: plays its own motions and cannot act a person's part |
| `duplicate` | looks like another entry (a second copy for one event): valid, but not for lists and random draws |

## Adding models

1. Add a row at the **end** of `catalog_models.inc` with the next number. The key is `<source>/<ID in the importer's manifest>`.
   A new person or kind needs a `C(...)` line too.
2. Raise `CATALOG_VERSION` by one, once per release that adds rows.
3. `ctest -R '^catalog'`. With your own imports: `RECVX_TEST_MODS=<mods folder> ctest -R catalog_list` also names every usable
   imported model without a row.
4. When releasing: `recvx-model-catalog --list > pc/tests/model_catalog.txt`. In that file's diff only the first line may change
   and lines may be added at the end.

A new importer also needs its source in `pc/tools/model_catalog.c` and in the test. A model the importer only exports and the
game cannot use (Outbreak's cutscene, high-detail and enemy models) gets no ID.
