# Restored items

Five items exist in the original data, with stats, a name and a price, but no
chest, shop, drop or script gives them out. The port adds one source for each.
`data/restored-items.json` holds the sources and `tools/restored_items.py`
applies them to the shop, drop and guide tables. This is
[DIV-018](source-divergences.md).

| Item | Native ID | Source | Why there |
| --- | --- | --- | --- |
| Pico Magnum | `22` | shop 4 (Truce and others), 1,800 G | below the Plasma Gun, sold in the same shop |
| Dark Saber | `07` | shop 6 (Porre), 8,700 G | an early, costly sword that later finds overtake |
| Graedus | `29` | shop 10 (Kajar), 12,000 G | its price and power fit the 12000 B.C. stock |
| Relic | `B8` | drop, Giga Gaia (`D1`) | the enemy's drop slot is empty in the original |
| Seraph Song | `B9` | drop, Diva Mayoné (`A0`) | the enemy's drop slot is empty in the original |

- **Graedus** keeps its original effect record `0E 32 05`: a chance to halve
  the enemy's HP, except against bosses.
- **Seraph Song** keeps its original record, which slowly restores MP in battle.
- **Relic** has an empty record in the original. The port gives it Magic
  Defense +15 through `event_relic_record`, in the original record format. The
  original name is the placeholder "Accessory"; the port calls it Relic.
- The two drops are read by `enemy_drop()` in `src/battle/battle.c`, so a win and a
  Charm both use them.
- The item guide names each item as the game does and lists its source; the
  Bestiary shows the two drops.

## Checks

- `tools/checks/test_restored_items.py`: one source per item, stock order, guide text.
- `tools/checks/test_shop_assets.py`: names and descriptions.
- On the cartridge: each item bought from its shop, and each drop received
  after beating the enemy at the `boss-giga-gaia` and `boss-diva-flea`
  checkpoints.
