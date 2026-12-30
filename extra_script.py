# See https://docs.platformio.org/en/latest/manifests/library-json/fields/build/extrascript.html
Import("env")
import subprocess
import sys
from os.path import getmtime, isdir, isfile, join, realpath
# Base srcFilter. Cannot be set in library.json.
src_filter = [
    "+<resources>",
    "+<locale>",
    "+<source>"
]

for item in env.get("CPPDEFINES", []):
    # Add generated view directory to include path dependending on VIEW_* macro
    if isinstance(item,str) and item.startswith("VIEW_"):
        view = f"ui_{item[5:]}".lower()  # Ex value: "ui_320x240"
        env.Append(CPPPATH=[realpath(join("generated", view))])
        src_filter.append(f"+<generated/{view}>")
        gen = join("generated", view)
        # EEZ exports used by the pluggable view: widget names are derived from the objects struct
        if isfile(join(gen, "eez_names.c")) and getmtime(join(gen, "screens.c")) > getmtime(join(gen, "eez_names.c")):
            subprocess.check_call([sys.executable, join("tools", "eez_names.py"), gen])
        # declarative layouts: compile XML + referenced SVGs into the firmware
        if item == "VIEW_LARGE":
            subprocess.check_call([sys.executable, join("tools", "gen_ui_bundle.py"), join("layouts", "large"), "assets",
                                   join(gen, "ui_bundle.c")])
            # helix-xml headers include LVGL as <core/...>, <misc/...>
            lvgl = join(env.subst("$PROJECT_LIBDEPS_DIR"), env.subst("$PIOENV"), "lvgl")
            if isdir(join(lvgl, "src")):
                env.Append(CPPPATH=[join(lvgl, "src")])
    # Add portduino directory to include path dependending on ARCH_PORTDUINO macro
    elif item == "ARCH_PORTDUINO":
        env.Append(CPPPATH=[realpath("portduino")])
        src_filter.append("+<portduino>")

# Only `Replace` is supported for SRC_FILTER, not `Append` or `Prepend`
env.Replace(SRC_FILTER=src_filter)

# Dump construction environment (for debug purposes)
# print("meshtastic-device-ui Library ENV:")
# print(env.Dump())
