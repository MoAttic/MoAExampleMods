"""Readers, writers and rules that every converter shares. Nothing here names a game."""


class SourceError(ValueError):
    """Input that breaks its form. Nothing is guessed and nothing is returned."""
