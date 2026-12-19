# Decisions

Why things are the way they are. Newest first.

## Our layout lives in `scwx-qt/source/scwx/qt/grui/`

The folder is not called `gr`, because upstream already has a `scwx::gr`
namespace for placefiles and the two collide. Edits to upstream files are small
and marked `FORK:`.

## The original layout stays available

It is the fallback when something in ours breaks, and it makes comparing with
upstream easy. Each layout saves its window state under its own version number,
so switching does not scramble the other one.

## Unbuilt controls are shown disabled

The layout matches the agreed mockup from the start. A control is enabled in the
change that makes it work.

## Level 2 first

Product buttons use Level 2 when the radar has it. Terminal radars (TDWR) only
publish Level 3, so they use that. A product the radar is not sending is
not swapped for another one silently.

## TORR and TORE follow TOR on the map

Upstream draws all tornado warnings as one layer, so they cannot be hidden
separately yet. Their counts are separate. The TORR and TORE boxes stay disabled
until that layer is split.
