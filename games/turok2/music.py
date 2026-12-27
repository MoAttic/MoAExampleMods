"""Music of the second game. Offsets hold for the cartridge NT2X revision 0 only."""

from core.n64music import Score, table_songs
from games.turok2.audio import SAMPLES, SOUND_FILE

# The Port of Adia is the archives 51 to 59.
SCORE = Score((0x1E0014, 0x480014, SAMPLES), lambda source: table_songs(source, SOUND_FILE), 0x5A, {"adia": range(51, 60)})
