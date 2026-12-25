"""The layout row of the cartridge NTUP revision 1. A batch owns its vertices, so its words differ from the later games."""

from core.catalog import Layout

LAYOUT = Layout(
    pack="turok1",
    title="Turok: Dinosaur Hunter",
    sha256="0b55834cd737391353c2359f225253e6a2e9bf2121080d376aef7f9a36871d44",
    root=0x1F00,
    slots={"objects": 0, "pictures": 3, "sounds": 5, "levels": 6, "warps": 8},
    planes=True,
    words={"texture": 0, "colour": 2, "scale": 4},
)
