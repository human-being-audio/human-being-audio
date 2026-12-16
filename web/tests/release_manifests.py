"""Write the factory's manifests for small test packages of every released product to stdout."""

import json
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from factory.release import release


def manifests():
    with TemporaryDirectory() as tmp:
        directory = Path(tmp)
        for slug, settings in release.PRODUCTS.items():
            if "stage" in settings:
                continue
            item = release.product(slug)
            for filename in item["assets"].values():
                (directory / filename).write_bytes(filename.encode())
            release.record(item, directory, "a" * 40)
            yield json.loads((directory / "release.json").read_text())


if __name__ == "__main__":
    print(json.dumps(list(manifests())))
