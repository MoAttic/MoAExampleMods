/* The export of every sound of a cartridge as it is stored. A cartridge has a bank of effects and a bank of the instruments of its
 * music. Each sound of both becomes a WAV file under its number, decoded and with nothing else done to it: not mixed, not made louder,
 * not resampled. data/<pack>/sounds.json names every number with its file and its loop, or as empty. It names no game.
 *
 * An effect is audio/<pack>/sfx/<number>.wav, with the number that the effect tables use. A sound of an instrument is
 * audio/<pack>/instruments/<instrument>-<number>.wav, and one of the drum set audio/<pack>/instruments/drums-<number>.wav, which the
 * list calls instrument -1. */
#ifndef CORE_SOUNDS_H
#define CORE_SOUNDS_H

#include "core/n64audio.h"

void sounds_export(Pack *pack, BankPlace effects, BankPlace instruments);

#endif
