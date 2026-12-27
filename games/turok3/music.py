"""Music of the third game. Offsets hold for the cartridge NTKP revision 0 only."""

from core.n64music import Score, table_songs
from games.turok3.audio import SAMPLES, SOUND_FILE

# Chapter 2 is the archives 14 to 30. The arena stands for all of them, so a match picks one song of the whole chapter.
SCORE = Score((0x1E0034, 0x800014, SAMPLES), lambda source: table_songs(source, SOUND_FILE), 0x62, {"c2": range(14, 31)})
