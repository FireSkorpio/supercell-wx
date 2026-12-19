# Changelog of this fork

What this fork changes compared with upstream Supercell Wx. Newest first.

## Milestone 2: GR-style dark layout (waiting for a test on the real PC)

Added:

- GR-style menus, toolbar, status bar and a Product/Tilt panel.
- Floating Active Warnings window. Nearest first, click for the text,
  double-click to go to the nearest radar. It folds by itself while there are
  no warnings.
- Dark theme, and an outline around the active panel.
- Panel presets, a threshold dialog, and a button that stops and starts
  polling.
- "Dark" map style for OpenFreeMap.

Changed:

- On the first start, every panel's map style is set once to a dark one.
  Products are left alone. Change it under View > Map Style.
- Stopping automatic updates now really stops the downloads.

Not built yet, and shown disabled: cross section, 3D volume, storm motion,
dealias, NROT, MEHS, POSH, VILD, polling settings, declutter, map layers such as
counties and places, hiding one warning, AVSET and SAILS.

The original layout is still there under Windows > Use the Original Layout.

## Milestone 1: architecture guide

- Added `docs/ARCHITECTURE.md`.

## Milestone 0: first build

- Added `docs/BUILD.md`.
