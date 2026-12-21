# ADR-0012: Unified Lighting Drawer & On-Canvas Elevation Stem Gizmo

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-14 |
| **Status** | Accepted |
| **Modules** | [`docs/chrome.md`](../chrome.md), `src/ux/editor/`, `src/engine/light*.c` |
| **Mocks** | [`mocks/0012-lighting-gizmo.html`](mocks/0012-lighting-gizmo.html) |

## Context

Each light source has its own world height `z` (not tied to any layer) that
directly controls shadow length and clearance over height-class layers. The
vision draft left the interactive on-canvas control scheme for light height
open, and ADR-0008 established that all layer shadow heights should be tunable
alongside lights and sun in one place.

## Decision

1. **Unified Lighting Drawer (`L`)** ([Gizmo Mock](mocks/0012-lighting-gizmo.html)):
   - Organizes all lighting state for the active level into three tabs/sections:
     **Sources** (Point/Cone, `z`, radius, core, intensity, softness, tint,
     cone angle/spread, light cookie asset picker), **Ambiance** (Outdoor &
     Indoor ambient, Sun/Moon controls, soft/hard shadows, contact AO), and
     **Layer Heights** (compact inline height slider for every layer in the
     level).
2. **Direct On-Canvas Elevation Stem Gizmo**
   ([Gizmo Mock, Option A](mocks/0012-lighting-gizmo.html)):
   - Selected lights display a ground crosshair `⊕` (drag XY), outer dashed
     radius ring + drag handle (and inner core preview; cone aim/spread handles
     for spotlights), and a **vertical elevation stem** rising from `⊕` to an
     elevated bulb handle `⊙` with a live `z: 1.80` monospace readout.
   - Dragging `⊙` vertically or scrolling (`Wheel` = `0.25g`, `Shift+Wheel` =
     `0.05g`, `Alt+Wheel` = Radius) updates shadows in real time via
     `render_light_dyn_*()` with zero UI chrome covering nearby cast shadows.

## Options Considered

- **Floating mini-popover next to the light**
  ([Gizmo Mock, Option B](mocks/0012-lighting-gizmo.html)): Rejected; overlaps
  and obscures the exact nearby cast shadows the user is trying to inspect
  while tweaking height.
- **Minimal canvas gizmo (XY + radius only; height strictly in Left Drawer)**:
  Rejected; makes `z` invisible on the map and breaks mouse-centric authoring.

## Consequences

- Light height becomes immediately legible on a 2D top-down canvas relative to
  nearby objects and walls, with zero obstruction during interactive tuning.
