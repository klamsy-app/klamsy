#!/usr/bin/env python3
"""Writes settings-cases.json: the full-screen pages of Settings in both themes and languages,
upright and turned, plus the model pages on a narrow screen with the longer Ukrainian text."""
import json
from pathlib import Path


def case(screen, theme, language, rotation=0, width=None):
    name = f"settings-page-{screen}-{theme}-{language}-r{rotation}"
    data = {"id": name + (f"-w{width}" if width else ""), "group": "settings-page",
            "scene": "VisualSettingsPageScene", "variant": screen, "theme": theme,
            "language": language, "rotation": rotation, "themeProbe": "none"}
    if width:
        data["width"] = width
    return data


cases = [case(screen, theme, language, rotation)
         for screen in ("list", "project", "models", "model-builtin", "model-added")
         for theme in ("light", "dark")
         for language in ("en", "uk")
         for rotation in (0, 90)]
cases += [case(screen, "light", "uk", width=320) for screen in ("model-builtin", "model-added")]

root = {"defaults": {"width": 390, "height": 844, "channelTolerance": 16, "maxDiffShare": 0.001},
        "cases": cases}
(Path(__file__).parent.parent / "settings-cases.json").write_text(json.dumps(root, indent=2) + "\n")
