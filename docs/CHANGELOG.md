# Changelog of this fork

What this fork changes compared with upstream Supercell Wx. Newest first.

## Milestone 3: chasers from Spotter Network (waiting for a test on the real PC)

Added:

- Spotter Network positions on the map, checked once a minute while polling is
  on. Hover for name, speed, direction and age. Click to select.
- Chasers window (toolbar button or Chasers menu) with a team list, everyone,
  and spotter reports. The team is saved.
- The team is drawn bigger, with names, direction arrows and trails. Everyone
  else can be shown, dimmed (the default) or hidden.
- A position older than 10 minutes turns into a hollow yellow ring with its age.
  The limit can be changed.
- Follow mode. The map stays on one chaser and changes to the nearest radar by
  itself. That change can be turned off.
- Spotter reports from the last 3 hours, as lettered squares.

Changed:

- The storm reports button now works. It shows Spotter Network reports.

Limits:

- Trails start when the app starts, and are gone when it closes.
- Speed is worked out from two positions, so it takes a minute or two to appear.
- Chasers are hidden while looking at radar from more than 3 hours ago.

## Milestone 2: GR-style dark layout (tried on the real PC)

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
