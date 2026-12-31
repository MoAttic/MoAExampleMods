# Which body and which clips a fighter gets

A game may show a fighter in more than one body: that of its matches, that of its story and that of its cutscenes. Turok 2 and Turok 3 hold
such bodies, and `src/core/pairing.c` compares them as they stand in the cartridge:

1. The fighter wears the whole body with the most triangles. A whole body has a head, a trunk, both arms and both legs, so a bust of a
   close shot never wins.
2. It plays the set of clips that shows the most of its moves. A clip counts by its motion number, which the objects of a game share.
3. Where the two come from different objects, the body is laid on the joints of that set and plays its clips. That is the retrofit.
4. Of two that are equal, the one of the matches is taken.

The bodies that were not chosen stay as [further looks](Fighters.md#further-looks). A body whose own clips show more moves than a match does
is refused with its name, for then its own clips have to be read and no retrofit is right.

`preview_model` in an entry of `pack.json` names a second model on the same rig that the menus alone show, and `preview_clips` names clips
for it in `data/<pack>/<fighter>/preview_clips.json`. An export needs them only where the best body cannot be worn in a match. No fighter
here is such a case, so each entry holds one model.

## The heroes of Turok 3

The clips of an object, as the decomp of the cartridge counts them. The 19 clips of a match, object 7, are the set that the fighters keep.

| Fighter | Body | Triangles | In a match | Its own clips |
|---|---|---|---|---|
| Danielle | 519 | 1711 | 219 to 268 | 16 |
| Joseph | 541 | 1607 | 219 to 268 | 11 |
| Joshua | 529 | 1357 | 219 to 268 | 9 |
| Adon | 513 | 1691 | 219 to 268 | 20 |

Adon has more clips of her own than a match has, but those play scenes. The number of clips does not decide, the moves that they show do.
