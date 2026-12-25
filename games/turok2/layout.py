"""The layout row of the cartridge NT2X revision 0."""

from core.catalog import Layout

LAYOUT = Layout(
    pack="turok2",
    title="Turok 2",
    sha256="9bf5a28d059f0a2ce8a5bfb8aaa9ba2bfbd204c1bc889198ed70fcb18db2647b",
    root=0xFCBFB4,
    slots={"objects": 0, "pictures": 3, "levels": 5},
    planes=True,
    words={"texture": 0, "mirror": 2, "colour": 3, "scale": 5},
)
