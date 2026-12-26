"""Rage Wars. The native importer of the game makes its pack, so this package offers none. It joins the levels of that pack."""

from core.pack import Converter

PACKS: dict[str, Converter] = {}
