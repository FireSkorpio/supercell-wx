# Changelog of this fork

What this fork changes compared with upstream Supercell Wx. Newest first.

## Hurricanes

Added to the Outlooks tab, from the National Hurricane Center:

- Storm tracks: the forecast cone and track of every storm in the Atlantic and the
  eastern Pacific, with its strength at each point, and the coasts with hurricane and
  tropical storm watches and warnings.
- Wind fields: where winds are over 39, 58 and 74 mph now, and in the forecast.
- Next 7 days: where storms may form, with the chances.
- The discussion of each storm, or the outlook for the tropics when there is none.
- Pointing at a place on a track says when the storm is there, and how strong.
- Past storms too, for the time on screen.

Limits:

- Past storms go back to 2008, their wind fields to 2009. Past 7-day outlooks
  go back to May 2023.
- Checked live only without a storm, because there was none in December.

## Rain and climate outlooks

Added to the Outlooks tab:

- Excessive rainfall outlooks of the Weather Prediction Center for days 1 to 5, with
  the discussion. For past events too, back to at least 2018.
- Temperature and precipitation outlooks of the Climate Prediction Center for 6 to 10
  days, 8 to 14 days, next month, and three months at a time up to a year ahead.

Limits:

- Climate outlooks are only available live. In the past, the tab shows the discussion
  of that time and says that there is no map.

## Data tabs and SPC outlooks

Added:

- A row of tabs above the toolbar: Radar, Composites, Satellite, Outlooks and Models.
  Composites, Satellite and Models are greyed out until they are built.
- The Outlooks tab shows the outlooks of the Storm Prediction Center on a map of the
  country: days 1 and 2 with tornado, wind and hail chances, day 3, and days 4 to 8.
  Hatched areas have denser lines for higher intensity groups.
- Tornado watches (red), severe thunderstorm watches (blue) and mesoscale discussions
  (purple) that are in effect, with a list. A click on one shows its text.
- Pointing at a place says what the risk is there.
- Everything follows the time on screen, so a past event shows the outlook, watches and
  discussions of that time.
- GIS > SPC Watches and GIS > SPC Mesoscale Discussions draw the outlines on the radar
  maps too. Both are off until turned on.

Limits:

- An outlook that is over is marked, in case the center stops updating a file.
- About 95 MB more memory once the tab has been opened, and nothing before that.

## Custom products

Added:

- Products can be written as small text files, in the format GR2Analyst uses for its
  user defined products (`.rsl.txt`). They are in the new CUSTOM PRODUCTS part of the
  side panel and under Derived > Custom Products, for live radar and past events.
- Six examples to start from: CR (composite reflectivity), H50 (height of the 50 dBZ
  core above freezing), KDPC and ZDRC (KDP and ZDR columns), ROT (low-level rotation)
  and VII (ice in a storm).
- Derived > Custom Products > Open Folder shows where the files are. A file that is
  added, changed or removed there shows up in the app right away.
- A file with a mistake is greyed out. Pointing at it says which line is wrong.

Fixed:

- The side panel and the status bar kept the numbers of the last scan while a map
  said there is no data.

Limits:

- Up to 16 at once, and they reach 230 km.
- Only the heights of 0 and -20 C are known. Other temperatures are worked out from
  those two, so they get less sure the further away they are.
- KDP, ZDR and CC need a radar with dual polarization, which came between 2011 and
  2013.
- Only made from the public guide to the format. A file that uses something the guide
  does not have may be greyed out.

## Coloring by precipitation type

Added:

- The T button in the toolbar, or the T key, colors BR by what falls at the
  ground: blue for snow, pink for freezing rain, purple for sleet or a mix. Rain
  keeps its usual colors. It is off until turned on, and stays the way it was.
- The type is from the HRRR, a forecast model that NOAA runs every hour. The
  INFO panel shows which hour is on the screen, and pointing at the map shows the
  type next to the value. It works for past events back to 2014.
- Each type has its own color table in `res/palettes/fork/`. To use others, put
  the path of a `.pal` file in `precip_snow_colors`, `precip_mix_colors` or
  `precip_freezing_rain_colors` in the `gr` part of `settings.json`. The key is
  `precip_types_key` there.

Fixed:

- Smoothed radar data had stray dots along its edges, in colors that did not
  belong there.

Limits:

- It is a forecast for the hour, not a measurement. In 10 winter storms it agreed
  with weather stations for 92% of the snow and 91% of the rain. It is weaker
  with ice: 49% of the freezing rain had the right color, and 70% was shown as
  some kind of ice.
- Only for BR from Level 2, and turning it on changes panels with BR to that.
- Only in the lower 48 states and close to them.
- It is about the ground. Higher tilts show the type below them.

## Sharper echo tops and VIL

Added:

- ET and VIL are worked out from Level 2, in steps of half a degree by 250 meters.
  The radar's own have one degree by one kilometer. The buttons use the new ones.
  The radar's own are still there on the 8 and 7 keys, and for terminal radars.
- They change while a scan is going on, instead of once it is done.
- VILD, MEHS and POSH have the same finer steps, and came a little closer to the
  radar's own hail numbers.

Limits:

- VIL is not cut off at 80 like the radar's, so the strongest cores can read much
  higher.
- Both reach 345 km. Echo tops close to the radar can be too low, because no tilt
  reaches the top of the storm there.

## Distance tool

Added:

- Measure distance button in the toolbar, next to the one that moves the map, or
  the R key. Drag on the map to see how far it is and in which direction. Every
  panel shows the same line.
- A click removes the line. Ctrl and dragging still moves the map, and the wheel
  still zooms. R, Escape or the move button go back to moving the map.
- Miles or kilometers, like the rest of the app. The key is `distance_key` in the
  `gr` part of `settings.json`, and an empty one means no key.

Limits:

- While it is on, clicking a storm or chaser on the map does not select it.
  Picking a point for the Intercept window does work.

## VIL density, hail size and severe hail chance

Added:

- VILD (VIL density), MEHS (largest hail expected, in inches) and POSH (chance of
  severe hail, in percent). They are worked out from all tilts of a scan, so they
  have no tilt of their own. Each has its own color table in
  `res/palettes/fork/`, which can be swapped like any other.
- The heights where it is 0 and -20 C, which MEHS and POSH need. Live they come
  from the radar itself, and for past events from the nearest weather balloons.
  The INFO panel shows them as 0/-20C, in thousands of feet above sea level.
- Environment Settings in the Algorithms menu works now. It shows where the
  heights come from and lets you set them by hand. They show in blue then.

Limits:

- MEHS and POSH use the formulas that the radar uses for its own hail numbers,
  but per spot on the map instead of per storm. On two past storm nights MEHS was
  0.13 to 0.15 inches off on average and POSH 8 points. Single storms were off by
  up to 0.9 inches.
- VILD can run high in the strongest cores. It shows 10.2 at most.
- Storms very close to the radar are cut off at the top, because no tilt reaches
  up there, and far ones are seen by only a few tilts.
- Live, the picture is made of the newest sweep of each tilt, so parts of it can
  be a few minutes older than others.

## Hail, rotation and TVS markers, and Weather Service storm reports

Added:

- Hail markers: green triangles with the size the radar expects, from 1 inch by
  default.
- Rotation and TVS markers: yellow circles for rotation, from strength 5 by
  default, and red triangles for tornado vortex signatures, which always show.
- Local Storm Reports of the Weather Service, as round markers with the same
  letters as the square Spotter Network ones. Live, and for past events at the
  time things happened. They stay for 2 hours by default. Snow, rain and other
  reports are off by default.
- Each has details on hover and is on by default. The buttons are in the toolbar;
  sizes, strengths and times are in the Algorithms and Chasers menus. The storm
  reports button turns both kinds of report on or off.

Fixed:

- Hail in the Intercept window and the storm update never came in, because the
  archive that the app reads does not have it, also not live.

Limits:

- Hail markers are live only. For past events, a TVS shows if the radar's
  rotation list had one, without its speeds.
- Markers come from the radar of the active panel and show on every panel.
- Live reports can come in long after the fact, so a new one can appear with an
  old time.

## Normalized rotation (NROT)

Added:

- NROT on every tilt, from the dealiased Level 2 velocity. It shows how strongly
  the wind turns, made comparable at all distances from the radar. 1 is
  significant and 2.5 extreme; positive turns counterclockwise, like most
  tornadoes. It has its own color table (`res/palettes/fork/NROT.pal`), which can
  be swapped like any other.
- It is always dealiased, even with the Dealias button off, because wrapped
  velocity would look like the strongest rotation.

Limits:

- GR2Analyst does not publish its exact scaling, so our numbers are tuned on past
  tornadoes and will not match GR's one for one.
- Nothing is shown within 10 km of the radar, where ground clutter looks like
  rotation.
- Ground clutter just beyond 10 km can still show as strong rotation.

## Storm motion, storm relative velocity and dealiasing

Added:

- SRV on every tilt, worked out from full-resolution Level 2 velocity. It used to
  be the radar's own Level 3 SRV, which is only sent for the lowest tilt.
- Storm motion button in the toolbar. Automatic uses the average motion of all
  storms that the radar itself uses for its SRV. It can also follow the storm
  selected in the Intercept window, or be set by hand. The INFO panel shows it as
  SMV, in the direction storms come from and knots, in blue when it is not the
  radar's own.
- Dealias button in the toolbar and View menu, on by default and saved. It
  corrects velocity that wrapped around in strong wind, on BV and SRV. Checked
  against the Weather Service's own corrected velocity on two tornado outbreaks
  (KINX 2024-05-06, KTLX 2024-04-27): the same in 99.7% or more of the bins.

Limits:

- A motion set by hand lasts until the app closes. The next start is automatic.
- Without storms the radar sends a motion of 0 kt, so SRV looks like velocity.
- A radar that sends no Level 3 SRV, such as a terminal radar, has no automatic
  motion. Set one by hand.
- Dealiasing can still get a small patch wrong far from the radar, mostly beyond
  200 km.


Added:

- Link panels (toolbar button or Panels menu, on by default). Tilt, smoothing,
  threshold and map style change on all panels together. Each panel keeps its own
  product. The choice is saved.
- Hover labels say what each button, checkbox and number is and what it does,
  also for things that are not built yet.

Changed:

- Level 3 velocity lists all of its tilts. Radars split them over two products,
  and the higher ones were missing or blank.
- Level 3 storm relative velocity lists one tilt, because radars stopped sending
  the others.

Limits:

- A panel without the chosen tilt uses the closest one it has. Level 3 products stop
  at 3.1 degrees.
- A threshold is shared by panels with the same product. 20 dBZ means nothing to
  a velocity panel.
- A panel with "Link view" turned off in its right-click menu is left alone.

## Milestone 4: intercept tool and storm updates (tried on the real PC)

Added:

- Intercept window (toolbar button or Chasers menu). Pick who is driving, or a
  point on the map, and a storm. It shows distance, direction, where to go, when
  you get there and when the storm does, and how close the storm comes if you
  stay put.
- Storms from the radar's own tracking, as rings on the map and as a list with
  motion, rotation and hail. The selected one gets a track with times.
- It follows the rotation of a storm when the radar finds one, not the middle of
  the storm. That can be turned off.
- Mark your own spot on a storm, such as the hook, and set the motion by hand.
- Storm update text with location, motion, towns with times, warnings, hail and
  rotation. F9 copies it. The key is `storm_update_key` under `gr` in
  `settings.json`. How far and how long to look for towns is in the Chasers menu.
- Works with past events too, from a point on the map.

Changed:

- The Active Warnings window shows what was active at the time on screen when
  looking at a past event.
- Warnings for a past event download several at a time.

Limits:

- All of it is an estimate. Lines are straight, roads are not counted, and storms
  turn and change speed.
- Storms and rotation are as old as the last finished radar scan. Both are moved
  ahead to the present.
- The list is for the radar on screen only.
- Radar hail sizes are only there for live radar. For past events the size comes
  from the warning.
- Warnings for a past outbreak can take a few minutes to load, and the archive server
  sometimes fails. Choosing the time again tries once more. Until then the text
  says "Warnings: not loaded".
- For a past event, the Active Warnings window names each warning by its last
  message. One that was an emergency for a while can show as confirmed. The storm
  update text uses the message from the time on screen.

## Milestone 3: chasers from Spotter Network (tried on the real PC)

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
