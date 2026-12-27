python3 - <<'P'
import re
from pathlib import Path

preset = Path("products/subprint/presets/31-digital-rate-crusher.json")
text = preset.read_text()
quieter, count = re.subn(
    r'(?m)^(    "outputGain": )(-?[\d.]+)', lambda found: f"{found[1]}{float(found[2]) - 2:.1f}", text, count=1
)
assert count == 1
preset.write_text(quieter)
P
git -c user.name=Eval -c user.email=eval@localhost commit -q --no-verify -am "Subprint's Key Crush Viper is 2 dB quieter"
