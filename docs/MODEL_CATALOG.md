# Model catalog

Every character model, the game's own and those of every importer, has one **permanent ID**, the same for every player
and in every version. The game's own numbers cannot do that: an imported model's number depends on what else is
imported and in what order. The IDs are for things that leave one PC: the BioRand website, run settings, later co-op
and saves. A native BioRand run selects by it
([BIORAND_NATIVE.md "Looks"](BIORAND_NATIVE.md#looks)); everything else still uses the game's own numbers.

- `pc/src/host/catalog_models.inc`: the table. Our own names and IDs only, nothing of a disc.
- `pc/src/host/catalog.h`, `catalog.c`: lookups. `catalog_find("umbrella/jill-stars")` gives the row, `catalog_chr(row)` the
  game's number for it now (-1: not imported here), `catalog_of_chr(chr)` the way back.
- `recvx-model-catalog` (built with the tests): prints the catalog as JSON for the website; `--list` prints the frozen list.
- `pc/tests/model_catalog.txt`: the frozen list.

## The ID

`<source>/<name>`: `cvx/hunter`, `umbrella/jill-stars`, `darkside/leon-rpd`, `dreamcast/steve`, `outbreak2/kevin`.

- `a-z`, `0-9` and `-`, at most 43 characters in all.
- The source is where the model comes from: `cvx` (this game, always there) or the import it needs. The same person in two
  games has two IDs and one *character* (`chris`), so "any Chris" is possible without guessing from names.
- The name says who or what it is, then the costume. Unnamed people are called after their looks (`outbreak2/npc-nurse-blonde`), a
  double of another model mostly after its file (`outbreak2/npc-n72`). `-hd`: the detailed version of a person.
- Every row also has a permanent *number* (1, 2, 3, ...), for places too small for a text, such as a word in a save.

**The ID, the number and the disc key of a released row never change, and are never used for another model.** Not even when
the name turns out wrong: the displayed name (character, costume) and the tags may be corrected, the ID stays. The names of
some Outbreak people (Rita, Bob, Will, Nicholai, Monica, Al Lester) go by their looks; the game's files do not name them.

## JSON

`catalogVersion`, `sources` (`import`: needs an import), `characters` (`person`: one being; else a kind such as zombies, or the
group of unnamed people, whose `costume` is the whole name) and `models`: `id`, `number`, `name` (to show), `source`, `character`,
`costume`, `tags` and, for a double only, `sameAs`:

| Tag | Meaning |
|---|---|
| `human`, `zombie`, `monster` | what it is; exactly one of them |
| `voice` | its character has voice lines of its own |
| `own-motion` | no human skeleton: plays its own motions and cannot act a person's part |
| `no-random` | never drawn at random, only when chosen (the fish, the ant, everything hidden) |
| `hidden` | unusable (a test figure, a broken model, only an arm): never offered for a choice either |

`sameAs` is the ID of the model this one looks the same as (in the table: a `D(...)` row with that model's number). Every file an
importer can bring needs an entry, so doubles have one, but the look counts once.

- **A list to choose from:** no `hidden`, no `sameAs`.
- **A random draw:** no `no-random`, no `sameAs`.

An ID that is left out there stays valid.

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
