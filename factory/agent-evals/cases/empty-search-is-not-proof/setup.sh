python3 - <<'P'
from pathlib import Path


def after_first_paragraph(path: str, text: str) -> None:
    file = Path(path)
    head, rest = file.read_text().split("\n\n", 1)
    file.write_text(f"{head}\n\n{text}\n\n{rest}")


after_first_paragraph("products/kick-stencil/README.md", "Datum lines the kick up with the bass on its sidechain.")
after_first_paragraph("products/hba-3x12/README.md", "Every Strand preset keeps its three clocks in step with the bar.")
after_first_paragraph("products/backplane/README.md", "Drop Bench on a drum bus and draw a curve for each band.")
P
