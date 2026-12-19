# Decisions

Why things are the way they are. Newest first.

## Spotter Network comes from its official API, not the placefile

The API at `https://www.spotternetwork.org/pages/api` gives a number, a name, a
position and a time for each person. A placefile only gives drawing
instructions, so a team list, trails and follow mode could not be built on it.
It needs no login or private ID.

## Contact details are never read

The feed can include phone numbers and email addresses. The parser skips those
fields, so they are not kept, shown or logged. Tests use made-up people only.

## Positions stay in memory

Spotter Network asks that its data is kept no more than 48 hours and is not
published again. We keep up to 3 hours, in memory only. The only thing saved is
the team, as spotter numbers.

## Speed is calculated, and unlikely speeds are dropped

The feed has no speed. It is worked out from positions 45 seconds to 10 minutes
apart. Anything above 150 mph is treated as a bad position and shows no speed.

## Following does not jump between radars

While following, the radar changes only when another one is more than 6 miles
closer, or when the current one is down. Otherwise it would flip back and forth
halfway between two radars.

## The chaser layer is not in the layer list

Upstream saves that list to `layers.json` and reads it back strictly. Keeping our
layer out means the file still works with the original app. It is turned on and
off from the Chasers menu.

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
