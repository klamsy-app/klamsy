#!/usr/bin/env python3
"""Generate tests/visual/cases.json from inventory.json (baselines + tap matrix + chains)."""
from __future__ import annotations

import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
INVENTORY = ROOT / "inventory.json"
OUT = ROOT / "cases.json"

PORTRAIT = (390, 844)
LANDSCAPE = (844, 390)
SCREEN_ROTS = (0, 90, 180, 270)
THEMES = ("light", "dark")

# Software/offscreen anti-aliasing slack when defaults stay strict (0.001).
# Smallest share per group that absorbs AA-only drift; never above 0.015.
# Applied only when the case has no higher inventory/baseline maxDiffShare.
AA_DIFF_GROUPS: list[tuple[re.Pattern[str], float]] = [
    # Shares from observed AA-only diffs under software/offscreen (+ small margin).
    (re.compile(r"^chain-clear-cancel-more-"), 0.012),
    (re.compile(r"^chain-rotate-while-sheet-"), 0.012),
    (re.compile(r"^tap-camera-quick-strip-quickQuality-"), 0.004),
    (re.compile(r"^tap-camera-quick-strip-quickTimer-"), 0.004),
    (re.compile(r"^tap-class-props-.*-light$"), 0.008),
    (re.compile(r"^tap-clear-annotations-"), 0.012),
    (re.compile(r"^tap-pack-edit-.*-light$"), 0.011),
    (re.compile(r"^tap-settings-display-colorSchemeSegments-"), 0.005),
    (re.compile(r"^tap-remove-photo-"), 0.012),
    (re.compile(r"^tap-menu-service-exportAnnotationsItem-"), 0.004),
    (re.compile(r"^tap-settings-model-addZipPackButton-"), 0.015),
    (re.compile(r"^tap-wizard-3-wizardChoosePhoto-"), 0.008),
]


def close_step(spec: str) -> dict:
    if spec == "back":
        return {"back": True}
    if spec == "tapOutside":
        return {"tapOutside": True}
    if spec.startswith("tap:"):
        return {"tap": spec.split(":", 1)[1]}
    if spec.startswith("tapOutside:"):
        return {"tapOutside": spec.split(":", 1)[1]}
    return {"tap": spec}


def rotations_for(control: dict, screen: dict, inventory: dict) -> list[int]:
    if "rotations" in control:
        return list(control["rotations"])
    vw = control.get("visibleWhen", "always")
    if vw == "portraitOnly":
        return [0]
    if vw == "rotatedOnly":
        return [90, 180, 270]
    if "rotations" in screen:
        return list(screen["rotations"])
    return list(inventory.get("rotations", SCREEN_ROTS))


def case_row(
    cid: str,
    group: str,
    scene: str,
    *,
    theme: str,
    rotation: int = 0,
    variant: str = "default",
    width: int = PORTRAIT[0],
    height: int = PORTRAIT[1],
    steps: list | None = None,
    target: str | None = None,
    max_diff_share: float | None = None,
    masks: list | None = None,
    props: dict | None = None,
    theme_probe: str | None = None,
    require_fields: list | None = None,
    expected_fail: str | None = None,
    coverage_control: str | None = None,
    coverage_screen: str | None = None,
) -> dict:
    row = {
        "id": cid,
        "group": group,
        "scene": scene,
        "width": width,
        "height": height,
        "rotation": rotation,
        "theme": theme,
        "variant": variant,
        "steps": steps or [],
    }
    if target:
        row["target"] = target
    if props:
        row["props"] = props
    if max_diff_share is not None:
        row["maxDiffShare"] = max_diff_share
    if masks:
        row["masks"] = masks
    if theme_probe:
        row["themeProbe"] = theme_probe
    if require_fields:
        row["requireFields"] = require_fields
    if expected_fail:
        row["expectedFail"] = expected_fail
    if coverage_control:
        row["coverageControl"] = coverage_control
    if coverage_screen:
        row["coverageScreen"] = coverage_screen
    return row


def add_baselines(cases: list, inventory: dict, fail_map: dict) -> None:
    themes = inventory.get("themes", THEMES)
    for base in inventory.get("baselines", []):
        rots = base.get("rotations", inventory.get("rotations", SCREEN_ROTS))
        for theme in themes:
            for rot in rots:
                cid = f"{base['id']}-r{rot}-{theme}"
                # Let the scene pick the grab target when rotation hides portrait chrome.
                target = base.get("target")
                if base.get("id") == "camera" and rot != 0:
                    target = None
                cases.append(
                    case_row(
                        cid,
                        base.get("group", "baseline"),
                        base["scene"],
                        theme=theme,
                        rotation=rot,
                        variant=base.get("variant", "default"),
                        target=target,
                        max_diff_share=base.get("maxDiffShare"),
                        theme_probe=base.get("themeProbe"),
                        require_fields=base.get("requireFields"),
                        expected_fail=fail_map.get(cid),
                        coverage_screen=base.get("id"),
                    )
                )
            # Landscape window for dialogs that historically used -land-
            if base.get("group") in ("settings", "dialogs", "wizard") and base.get(
                "includeLandscape", True
            ):
                cid = f"{base['id']}-land-{theme}"
                cases.append(
                    case_row(
                        cid,
                        base.get("group", "baseline"),
                        base["scene"],
                        theme=theme,
                        rotation=0,
                        variant=base.get("variant", "default"),
                        width=LANDSCAPE[0],
                        height=LANDSCAPE[1],
                        props={"windowMode": "landscape"},
                        target=base.get("target"),
                        max_diff_share=base.get("maxDiffShare"),
                        theme_probe=base.get("themeProbe"),
                        require_fields=base.get("requireFields"),
                        expected_fail=fail_map.get(cid),
                        coverage_screen=base.get("id"),
                    )
                )


def control_path_steps(control: dict, close_spec: str | None) -> list[dict]:
    name = control["objectName"]
    opens = control.get("opens")
    assert_open = control.get("assertOpen") or opens
    steps: list[dict] = [{"golden": "start", "assertVisible": name}]
    if control.get("tapOnly"):
        steps.append({"tap": name})
        steps.append({"waitMs": 160})
        steps.append({"golden": "after-tap"})
        return steps

    steps.append({"tap": name})
    steps.append({"waitMs": 240})
    if assert_open:
        steps.append({"golden": "open", "assertVisible": assert_open})
    else:
        steps.append({"golden": "open"})

    if close_spec:
        # Outside-dismiss must aim at the open surface, not the trigger: at r90/r270
        # the trigger's AABB "outside" often lands on the rotated panel and the
        # dismiss never runs.
        if close_spec == "tapOutside" and opens:
            steps.append({"tapOutside": opens})
        else:
            steps.append(close_step(close_spec))
        steps.append({"waitMs": 240})
        closed_assert: dict = {"golden": "closed"}
        if opens:
            closed_assert["assertHidden"] = opens
        closed_assert["assertVisible"] = name
        steps.append(closed_assert)

        if control.get("reopen", True):
            steps.append({"tap": name})
            steps.append({"waitMs": 240})
            reopen: dict = {"golden": "reopen"}
            if assert_open:
                reopen["assertVisible"] = assert_open
            steps.append(reopen)
    return steps


def add_control_matrix(cases: list, inventory: dict, fail_map: dict) -> None:
    themes = inventory.get("themes", THEMES)
    for screen in inventory.get("screens", []):
        for control in screen.get("controls", []):
            if control.get("skipMatrix"):
                continue
            rots = rotations_for(control, screen, inventory)
            closes = control.get("closes") or [None]
            if control.get("tapOnly"):
                closes = [None]
            for theme in themes:
                for rot in rots:
                    for close_spec in closes:
                        close_tag = "tap"
                        if close_spec == "back":
                            close_tag = "back"
                        elif close_spec == "tapOutside":
                            close_tag = "outside"
                        elif close_spec and close_spec.startswith("tap:"):
                            close_tag = close_spec.split(":", 1)[1]
                        elif close_spec:
                            close_tag = str(close_spec).replace(":", "-")
                        cid = (
                            f"tap-{screen['id']}-{control['objectName']}"
                            f"-{close_tag}-r{rot}-{theme}"
                        )
                        variant = control.get("startVariant", screen.get("startVariant", "default"))
                        cases.append(
                            case_row(
                                cid,
                                "tap",
                                screen["scene"],
                                theme=theme,
                                rotation=rot,
                                variant=variant,
                                target=screen.get("target") or control["objectName"],
                                steps=control_path_steps(control, close_spec),
                                require_fields=screen.get("requireFields"),
                                expected_fail=fail_map.get(cid),
                                coverage_control=control["objectName"],
                            )
                        )


def add_chains(cases: list, inventory: dict, fail_map: dict) -> None:
    themes = inventory.get("themes", THEMES)
    for chain in inventory.get("chains", []):
        rots = chain.get("rotations", inventory.get("rotations", SCREEN_ROTS))
        for theme in themes:
            for rot in rots:
                cid = f"{chain['id']}-r{rot}-{theme}"
                cases.append(
                    case_row(
                        cid,
                        chain.get("group", "chains"),
                        chain["scene"],
                        theme=theme,
                        rotation=rot,
                        variant=chain.get("startVariant", "default"),
                        target=chain.get("target"),
                        steps=list(chain.get("steps", [])),
                        max_diff_share=chain.get("maxDiffShare"),
                        expected_fail=fail_map.get(cid),
                        coverage_screen=chain["id"],
                    )
                )


def add_camera_menu_baselines(cases: list, inventory: dict, fail_map: dict) -> None:
    """Camera ⋮ when turned (pack row in menu)."""
    themes = inventory.get("themes", THEMES)
    for theme in themes:
        for rot in (90, 270):
            cid = f"camera-menu-r{rot}-{theme}"
            cases.append(
                case_row(
                    cid,
                    "camera",
                    "VisualCameraScene",
                    theme=theme,
                    rotation=rot,
                    variant="menu",
                    target="actionsMenuRotatedPanel",
                    expected_fail=fail_map.get(cid),
                    coverage_screen="camera-menu",
                )
            )


def apply_aa_diff_overrides(cases: list[dict]) -> None:
    """Attach AA slack to known anti-aliasing-noisy case id groups."""
    for case in cases:
        cid = case["id"]
        for pattern, share in AA_DIFF_GROUPS:
            if not pattern.search(cid):
                continue
            existing = case.get("maxDiffShare")
            if existing is not None and float(existing) >= share:
                break
            case["maxDiffShare"] = share
            break


def main() -> None:
    inventory = json.loads(INVENTORY.read_text(encoding="utf-8"))
    fail_map = {
        row["id"]: row.get("reason", "expected fail")
        for row in inventory.get("expectedFail", [])
        if row.get("id")
    }
    cases: list[dict] = []
    add_baselines(cases, inventory, fail_map)
    add_camera_menu_baselines(cases, inventory, fail_map)
    add_control_matrix(cases, inventory, fail_map)
    add_chains(cases, inventory, fail_map)

    apply_aa_diff_overrides(cases)

    # Stable order for sharding / diffs.
    cases.sort(key=lambda c: c["id"])

    doc = {
        "defaults": {
            "width": PORTRAIT[0],
            "height": PORTRAIT[1],
            "channelTolerance": 16,
            "maxDiffShare": 0.001,
            "insetTop": 24,
            "insetBottom": 48,
        },
        "cases": cases,
    }
    OUT.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
    groups: dict[str, int] = {}
    for c in cases:
        groups[c["group"]] = groups.get(c["group"], 0) + 1
    aa_n = sum(1 for c in cases if any(p.search(c["id"]) for p, _ in AA_DIFF_GROUPS))
    print(f"Wrote {len(cases)} cases to {OUT}")
    for g, n in sorted(groups.items()):
        print(f"  {g}: {n}")
    print(f"  aaDiffOverrides: {aa_n}")


if __name__ == "__main__":
    main()
