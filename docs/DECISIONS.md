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

## Storms come from the radar's own products

Tracks (NST), rotation (NMD) and hail (NHI) are Level 3 products that the radar
computes itself. The app does not guess storms from the picture. NHI is no longer
in the AWS archive, so past events have no radar hail size.

## Rotation is placed at three quarters of the scan

The rotation list carries the start time of the scan, but shows where the rotation
was at the last low sweep. Taking the start time put the Barnsdall, OK tornado of
2024-05-06 about 4 miles ahead of its real place. Checked against the velocity data
of KINX on that day and KDGX on 2023-03-25, the positions fit 70 to 80 percent of
the way through the scan. The middle of a storm fits the start of the scan within
about a minute, so it is left there.

## The meeting point is ahead of the storm

The default is 15 minutes early, at 45 mph in a straight line. The line may still
pass close to the storm, and then the window says so. There is no road routing.

## Motion: by hand, then radar, then warning

A motion set by hand always wins. New storms have none from the radar until the
second scan, so the motion in a warning for that spot is used until then.

## Towns come from the Census Bureau

`scwx-qt/res/fork/towns.csv` is made by `tools/fork/make_towns.py` from the 2024
Gazetteer and population files. It is US government data in the public domain. It
is built in, so it works without a connection.

## "Not loaded" is not "none"

The update text only says that there are no warnings for a spot after warnings from
around that time were loaded.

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

## Linked panels follow what was changed, not what is on screen

Link panels passes a change on at the moment it is made. Comparing the panels all
the time would not work, because a panel may be on the closest tilt it has, and
clicking such a panel would then move all the others. The angle of a Level 3 tilt
comes from its name, checked against current files from several radars.

## SRV is made from Level 2, with the radar's own storm motion

Radars stopped sending Level 3 SRV above the lowest tilt in 2023, so SRV is worked
out from Level 2 velocity. The automatic storm motion is the one the radar used
for its own lowest tilt SRV (halfwords 51 and 52 of its product description
block). Our SRV of the lowest tilt matched the radar's in 94.5% (KINX) and 96.8%
(KTLX) of the bins, which also checked the sign.

## Velocity is dealiased by regions

The sweep is split into regions of similar velocity, which are joined one by one,
the longest shared border first, each moved by whole wraps. It takes about 40 ms
for a sweep. Corrected values do not fit in 8 bits, so the view gets a copy of
the sweep with 16-bit velocity (half a meter per second, offset 512). The same
copy is given to every panel that asks for the same sweep, motion and setting,
which also tells a panel when there is nothing new to draw. The color bar shows
the same range as before.

## Normalized rotation is our own tuning of the published method

GR2Analyst's method is published only in outline (Gibson, quoted by Lemon and
others on Greensburg 2007): the azimuthal derivative of a surface fitted to 5x5
or 3x3 bins of dealiased velocity, divided by a range-dependent value into -5 to
+5. The divisor is not published. Ours:

- A 3x3 median first, to remove single bad bins.
- A plane fitted by least squares to 5 gates by 5 radials at half a degree (3 at
  one degree), whose slope across the beam is the shear (Smith and Elmore 2004).
- Shear divided by 0.012 per second. Beyond 30 km it is multiplied by the square
  root of the distance over 30 km, because background shear only falls about 1.6
  times from 30 to 200 km and a straight line made far noise look strong.
- Nothing within 10 km.

Tuned on three past severe nights at 0.5 degrees. The Osage County tornado (KINX
2024-05-06, 69 km) peaks at 2.7, and about 3.2 at 1.3 degrees. Moore (KTLX
2013-05-20, 23 km) is far above 5. KTLX at 2024-04-28 03Z peaks at about 1.5 in
the storms. 99% of all bins stay under 0.7 in the first and last, and under 1.0
for Moore. Ground clutter just beyond 10 km still reached 3.0 (KINX) and 5.4
(KTLX), so a high number close to the radar needs a look at the other products.

## Hail and TVS tables come straight from the Weather Service

NHI (hail) and NTV (tornado signatures) are not in the AWS archive, not even for
the current hour (checked 2026-12-22). The Weather Service web server
(`tgftp.nws.noaa.gov`) has the newest one of each radar. `storm/live_table.cpp`
gets those two small files once a minute while something shows them, and keeps 3
hours for loops. The upstream reader for that server was not used, because it
first lists about 90 folders.

NTV finds signatures that the rotation list (NMD) does not flag. On the evening of
2026-12-22 KPOE had one in NTV and none in NMD. So markers use NTV, plus any that only
NMD has.

## Storm reports come from the Iowa Environmental Mesonet

It offers every Local Storm Report as one list for any time, without a key, and
upstream already uses the site for old warnings. The Weather Service's own site
only has the text of each bulletin, and only recent ones. Live asks every 2
minutes. Past events are loaded in 6 hour blocks.

## Echo tops, VIL, VIL density, MEHS and POSH are worked out from Level 2

`storm/hail.cpp` puts every tilt on a grid of half a degree by 250 m, which is as
sharp as the low tilts are, and works up each column. All 14 tilts take about 0.2
seconds, once per scan for all panels.

- VIL: `3.44e-6 * Z^(4/7) * dh`, summed over the column (formula as in NWS Eastern
  Region TA 2005-01). VIL density is that divided by the height of the 18.3 dBZ echo
  top above the radar. 3.5 g/m3 is the usual mark for severe hail (Amburn and Wolf
  1997).
- MEHS and POSH: the radar's own Hail Detection Algorithm (Witt and others 1998,
  and the WSR-88D algorithm description). It adds up the hail energy above the
  freezing level, with full weight above -20 C. The radar does this per storm cell,
  we do it per column.

Choices, each checked against the radar's own products for KINX 2024-05-07 02:33Z
and KTLX 2024-04-28 03:00Z:

- VIL uses the strongest gate within about half a degree and half a kilometer,
  because the radar uses the strongest one in cells of a degree by a kilometer.
  With only the gate right above each spot, ours was 15% too low even at its
  strongest spot in each of the radar's cells.
- No 56 dBZ limit. The first VIL product had one, but today's (DVL) does not act
  like it. Averaged over the radar's cells, ours is 1.00 (KINX) and 1.05 (KTLX)
  times DVL in total, with a correlation of 0.94. Where DVL is 30 or more it is
  0.95 and 0.87.
- Echo tops use only the gate right above. Against the radar's own (EET, KINX) the
  average error is 0.5 km for tops above 8 km and 0.9 km for lower ones.
- Hail uses the strongest average of 3 gates, so that one bad gate does not make
  hail.
- The threshold for POSH uses the freezing level above sea level. Each radar's NHI
  table prints its own offset, which is -121 plus 57.5 times the height of the radar
  (checked for KTLX and KINX), so this is what the radar does too.

Against the radar's archived numbers per storm (average of 9 storms for KINX, 13 for
KTLX):

| | MEHS radar | MEHS ours | POSH radar | POSH ours |
|---|---|---|---|---|
| KINX | 0.83 in | 0.96 in | 34% | 37% |
| KTLX | 0.65 in | 0.71 in | 24% | 22% |

## Custom products use GR2Analyst's file format

There are already files around in that format, and it is described in a public guide.
The reader and calculator are our own, written from that guide, and the six examples
are ours too. No code from GR is used.

- `storm/custom_product.cpp` turns a file into steps and runs them for each place.
  A file can only do math on radar data. It cannot open files, use the network or
  run forever: files over 1 MB, deep nesting and more than three loops inside each
  other are refused.
- Missing values are -32 for BR and 0 for everything else.
- KDP is not in Level 2, so the app works it out from PHI like the radar does (Park
  and others 2009): the slope over 9 gates at 40 dBZ or more and over 25 below that,
  only where CC is 0.9 or more. Compared with the radar's own (N0K) for the same sweep,
  the correlation is 0.88 for KTLX 2024-04-28 and 0.85 for KINX 2024-05-07. Where it
  is 1.5 or more, the averages are 2.08 against 2.02 and 2.21 against 2.12.
- The grid is half a degree by 250 m to 230 km. One product takes 6 to 270 ms per
  scan on this PC.
- The examples are copied to the folder only when the app makes the folder, so
  deleting one is for good.
- A product keeps its number (USR1 to USR16) in the settings by the name of its file,
  so a panel still has the right one after a restart.

## Precipitation type comes from the HRRR model

The radar cannot see what reaches the ground. Its own classification (HCA) is
about the height of the beam, so rain that freezes near the ground looks like
rain. The HRRR gives rain, snow, sleet and freezing rain on a 3 km grid, for
every hour since 2014. It is on NOAA's open data on AWS, free and without a key.

- We take the hour closest to the scan from a run that is at least an hour old.
  The newest runs have no types in their first hour (F00).
- Only six fields are downloaded, by their place in the file: the four types,
  temperature and dew point. That is about 2.5 MB per hour instead of 150.
- The model has no type where it expects nothing to fall. There the closest type
  within 30 km counts if it is cold enough, and otherwise the wet-bulb
  temperature: snow up to 1 C, rain above.
- `grib/` reads the files. It is our own reader, about 400 lines, because it
  needs one grid and two ways of packing. The usual libraries (ecCodes, g2c) are
  large and would be a new dependency.

Compared with what 3,844 weather station reports saw in 10 winter storms from
2016 to 2026 (rows are the stations, columns ours):

| | Rain | Sleet or mix | Freezing rain | Snow |
|---|---|---|---|---|
| Rain | 745 | 26 | 18 | 34 |
| Sleet or mix | 1 | 9 | 2 | 16 |
| Freezing rain | 5 | 26 | 60 | 32 |
| Snow | 30 | 115 | 81 | 2644 |

## Freezing levels come from the radar, or from balloons

Live, the radar's NHI table has the heights it uses, so MEHS and POSH use the same.
It is not archived. Past events use the three nearest balloon launches within 350
miles, weighted by distance and by time between launches, from the Iowa
Environmental Mesonet. It is free and needs no key, and the app already uses it for
storm reports. If live heights are over 2 hours old, balloons are used too. On
2026-12-23 the two agreed within about 0.9 thousand feet for six radars, except the
freezing level at KICT, which was 1.3 lower from balloons. The same site has model
soundings, but answered only for recent days, not for 2013 or 2024.

## Outlooks come from SPC live, and from Iowa State for the past

SPC has GeoJSON files with the latest outlook, free and without a key. It keeps no
archive in that format, so past ones come from the Iowa Environmental Mesonet, which
also has the watches, discussions and texts, live and past.

- Days 4 to 8 moved to the folder of the other days on 2026-12-02. The old files are
  still there but no longer change, which is why the app checks the end time.
- Until March 2026 a hatched area meant a 10% chance of something significant. Since
  then there are three intensity groups. Both are read.
- The Outlooks tab has a map of its own instead of a layer on the radar maps. It is a
  bare MapLibre map with the provider and style of the first radar map, without roads,
  because the areas are solid colors that have to match the official ones.
- The tab hides the radar maps instead of closing them, so they keep their place and
  data. Closing the app goes back to the radar first, so that the window remembers the
  right panels.

## Hurricanes

- NHC has a list of the active storms (`CurrentStorms.json`) that names zipped
  shapefiles with the cone, track, coastal warnings and wind fields. They are free and
  need no key.
- Past storms use the same files, which stay on the server. A list of all storms says
  which ones there were at a time. The files are numbered and have no times in their
  names, so the app guesses the number from the start of the storm and looks closer
  from there. The page that lists them takes about ten seconds for each storm.
- Updates between two full advisories have the same forecast and are left out.
- Cone, winds and coasts have the usual colors of NHC, but tropical storm warnings are
  a lighter blue to be seen on the dark map.

## Rain and climate outlooks

- WPC has GeoJSON files of the latest excessive rainfall outlooks. Past ones come from
  Iowa State as a zipped shapefile, the only format it has them in. `shapefile.cpp`
  reads the polygons and the table, about 200 lines. Zip files were already handled by
  the app. Older than 2018 was not tried, except for May 2015, which it does not have.
- CPC outlooks come from the map service of the Weather Service. It can simplify the
  shapes to 0.03 degrees, which brings one map from 12 MB to about 0.6 MB.
- "Equal chances" is dark gray instead of the white that CPC uses, for the dark map.
