# Retired Dark Prototype Card Library

> Historical design reference only. These card definitions and their builder
> were retired when the project moved to the current mixed-element catalog in
> `Scripts/build_ten_card_catalog.py`. Do not run the old workflow below.

`Scripts/build_dark_card_library.py` owns the idempotent 20-card Dark catalog.
Each card has a unique `CardDefinitionId`, `CardKind`, and reusable trait metadata:

* Units use the `Zombie` trait.
* Support cards use the `Dark Support` trait.

The current library is:

| Card | ATK | Kind | Primary rules hook |
| --- | ---: | --- | --- |
| Gravebound Revenant | 2 | Unit | End-Phase battle return; grave-play ATK gain |
| Hollowwake Undertaker | 3 | Unit | Empty-field End-Phase return |
| Cryptcall Stray | 1 | Unit | Follows grave plays; discard ATK gain |
| Ossuary Hexer | 2 | Unit | Grave play detaches opposing Essence |
| Dreadbone Reaper | 4 | Unit | Detaches Essence to destroy after a grave play |
| Pale Covenant | 2 | Support | Answers opposing grave play; team boost |
| Tombmaw Executioner | 4 | Unit | Battle kill converts discard into grave play |
| Nightsoil Archivist | 2 | Support | When played, draw 2, then discard 2 |
| Gloamhand Medium | 2 | Support | Optional discard/draw exchange when played |
| Sepulcher Shepherd | 3 | Support | Discard 2 to play a Dark card from grave |
| Boneweft Host | 2 | Support | Attaches a Dark graveyard card as Essence |
| Necropolis Colossus | 1 | Unit | Continuous ATK per Dark card in grave |
| Gravebell Familiar | 1 | Unit | Draws and attaches Essence after a graveyard play |
| Catacomb Marshal | 3 | Unit | Recycles 1 Dark card; team +2 ATK |
| Ashen Scavenger | 2 | Unit | Gains ATK for each effect discard |
| Deathless Courier | 1 | Unit | Battle-destruction discard-to-hand recovery |
| Mourning Interdictor | 2 | Support | Main-Phase field response to opponent effects |
| Cryptgate Sovereign | 5 | Unit | Detaches 1 Essence; may play 1 graveyard card |
| Wakeborne Acolyte | 2 | Unit | May enter from hand after a grave play |
| Carrion Stitcher | 2 | Support | Discard trigger attaches the top deck card as Essence |

## Reusable engine pieces

The library uses generic authored triggers for graveyard plays, per-card discard
events, End Phase, opponent effect activations, and manual Main-Phase activation.
It also uses generic steps for empty-field checks, source-to-hand movement, permanent
and Battle-Phase ATK changes, legal-zone graveyard plays, and attaching cards as
Essence.

No card is implemented by display-name branching. Card-specific behavior is composed
from `FTCGCardEffectRef`, `FTCGEffectStep`, and filters, so later cards can reuse the
same primitives.

## Build and validation

The former builder and catalog validator no longer exist. The current standard
deck and catalog are validated by `TCG.Catalog.TenCardManifest` and
`TCG.Decks.Standard.TenDefinitionsThreeCopies` in the automation suite.
