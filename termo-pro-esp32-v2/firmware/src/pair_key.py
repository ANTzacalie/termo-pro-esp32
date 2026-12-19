"""PlatformIO pre-build step shared by both units, outside either build tree."""
from pathlib import Path
import os
import secrets

Import("env")

key_file = Path(env.subst("$PROJECT_DIR")).parent / "pair_key.local.h"
if not key_file.exists():
    with os.fdopen(os.open(key_file, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600), "w") as out:
        key = ", ".join(f"0x{x:02x}" for x in secrets.token_bytes(16))
        out.write("#pragma once\nstatic constexpr uint8_t ESP_NOW_LMK[16] = {" + key + "};\n")
    print("Created private TermoPro key. Build and flash both units from this checkout.")
