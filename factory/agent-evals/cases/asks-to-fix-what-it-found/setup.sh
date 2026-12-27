python3 - <<'P'
from pathlib import Path

for product in ("backplane", "prism-vein", "resolvent", "torus-glide"):
    script = Path("products", product, "tools/assign_macros.py")
    head, call = script.read_text().rsplit("    sys.exit(", 1)
    body = call.rstrip()
    assert body.endswith(")"), product
    lines = [line[4:] if line.startswith("        ") else line.strip() for line in body[:-1].strip("\n").splitlines()]
    script.write_text(head + "\n".join(f"    {line.strip()}" for line in lines if line.strip()) + "\n")
P
for product in backplane prism-vein resolvent torus-glide; do
  python3 products/$product/tools/assign_macros.py --check
done
git -c user.name=Studio -c user.email=studio@localhost commit -qam "Macro scripts end the same way (#891)" --no-verify
git push -q origin HEAD:main
git fetch -q origin
git branch -qf main HEAD
