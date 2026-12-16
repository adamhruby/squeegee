#!/usr/bin/env python3
"""Writes the panel SVGs into res/.

The panels follow the Squeegee style: the module paints the background, the controller
silhouette (res/DualSense-silhouette.svg, exported from the Figma design) and the lettering
in the colours picked in its menu. The SVGs written here only set the panel size and give a
flat default background (Eggplant) for anything that draws the bare SVG.

    python3 tools/dualsense/panels.py
"""
import os

H = 380
BG = "#531b93"  # Eggplant, the default background


def panel(hp):
    w = hp * 15
    return f"""<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{H}" viewBox="0 0 {w} {H}">
  <rect width="{w}" height="{H}" fill="{BG}"/>
</svg>
"""


root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "res")
for name, hp in (("DualSense", 30), ("DualSenseGates", 18), ("DualSenseFeedback", 18), ("DualSenseGyro", 18)):
    with open(os.path.join(root, f"{name}.svg"), "w") as f:
        f.write(panel(hp))
print("panels written")
