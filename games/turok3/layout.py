"""The layout row of the cartridge NTKP revision 0."""

from core.catalog import Layout

LAYOUT = Layout(
    pack="turok3",
    title="Turok 3",
    sha256="26520b99cbadf6a2f095ec94d898907901a9541703c34976f5f8c926bc90b706",
    root=0xDD59A4,
    slots={"objects": 0, "actors": 1, "pictures": 3, "levels": 5},
    planes=False,
    words={"texture": 0, "mirror": 1, "colour": 3, "scale": 5},
)
