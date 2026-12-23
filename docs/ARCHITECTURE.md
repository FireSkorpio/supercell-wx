# How the app is put together

This is a working map of the code for our fork: what lives where, how radar data gets from the
internet to the screen, and where our own code goes. It describes the code at upstream commit
`548ffc41`. Upstream's own overview is in [AGENTS.md](../AGENTS.md), and the build steps are in
[BUILD.md](BUILD.md).

Paths below are short forms:

- `qt/` means `scwx-qt/source/scwx/qt/`
- `wxdata/` means the folder of that name at the top of the repo

## The two halves

| Part | What it does | Uses Qt? |
|---|---|---|
| `wxdata/` | Downloads and decodes weather data. NEXRAD Level 2 and Level 3, warning text, GR placefiles, color tables. | No |
| `scwx-qt/` | The program itself: windows, maps, drawing, settings, sound. | Yes |

Keep to that split. Anything that only reads or computes weather data belongs in the `wxdata` style of
code, with no Qt in it, so it can be tested without opening a window.

### Inside `qt/`

| Folder | Job |
|---|---|
| `main/` | Start-up (`main.cpp`), the main window, theme, version info |
| `manager/` | Long-lived services, one of each: radar data, timeline, alerts, placefiles, settings, hotkeys, GPS, sound |
| `view/` | Turns one radar product into triangles and numbers ready to draw |
| `map/` | The map panel and every layer drawn on it |
| `gl/`, `scwx-qt/gl/` | OpenGL helpers, and the shader files |
| `model/` | Tables and lists shown in the interface (layers, alerts, radar sites, placefiles) |
| `settings/` | Every saved setting, its default and its limits |
| `ui/` | Dialogs, docks and buttons |
| `grui/` | **Ours.** See "Where our code goes" |

`main/main_window.cpp` (about 4,200 lines) connects all of it. It and `map/map_widget.cpp` (about 3,400
lines) are the two files most likely to conflict when we pull upstream, so we touch them as little as we can.

## From download to screen

1. **Ask for data.** A `ProviderManager` (inside `manager/radar_product_manager.cpp`) polls for new files.
   There is one for Level 2 archive files, one for Level 2 chunks, and one for each Level 3 product in use.
   The addresses it polls are defined in `wxdata/include/scwx/provider/`.
   - Level 2 archive: the `unidata-nexrad-level2` bucket
   - Level 2 live chunks: the `unidata-nexrad-level2-chunks` bucket. These arrive during the scan, which is
     why a low tilt can appear before the volume is finished.
   - Level 3: AWS, with NWS and Iowa State style servers also supported
2. **Announce it.** `RadarProductManager::NewDataAvailable` fires. There is one `RadarProductManager` for
   each radar site, shared by all panels on that site, so four panels do not download four times.
3. **Decode it.** The file is parsed on a worker thread by `wxdata` and kept in a limited cache
   (`manager/product_datastore.cpp`).
4. **Choose the sweep.** Each panel (`map::MapWidget`) owns a `view::RadarProductView`. Level 2 uses
   `level2_product_view.cpp`. Level 3 uses `level3_radial_view.cpp` or `level3_raster_view.cpp`.
   `ComputeSweep()` picks the tilt, works out the corner positions of every bin, and fills the color lookup table.
   It runs on a worker thread and holds `sweep_mutex()` while it does.
5. **Draw it.** `SweepComputed` tells `map/radar_product_layer.cpp` to copy the result to the graphics card.
   The shaders `gl/radar.vert` and `gl/radar.frag` then place it and color it.

Looping and stepping go through `manager/timeline_manager.cpp`. It sends one selected time to every panel,
waits for all of them to have that sweep, then moves on. That is what keeps panels in step.

## Layers

Each panel draws a stack of layers on top of the base map. `model/layer_model.cpp` owns the order, which
panels show which layer, and the opacity. It is saved in `layers.json`.

| Layer | File |
|---|---|
| Radar | `map/radar_product_layer.cpp` |
| Warning polygons, one layer for each type (tornado, severe, flash flood, marine, snow squall) | `map/alert_layer.cpp` |
| Placefiles, one layer each | `map/placefile_layer.cpp` |
| Storm tracks from Level 3 | `map/overlay_product_layer.cpp` |
| Radar sites, range ring, location markers | `map/radar_site_layer.cpp`, `radar_range_layer.cpp`, `marker_layer.cpp` |
| Color bar | `map/color_table_layer.cpp` |
| Product name, time, compass, active panel outline | `map/overlay_layer.cpp` |
| Drawing and measuring | `map/map_annotation_layer.cpp` |
| Chasers and spotter reports (ours, not in the layer list) | `grui/gr_chaser_layer.cpp` |
| Storms, the selected track and the intercept (ours, not in the layer list) | `grui/gr_storm_layer.cpp` |

A new kind of layer copies the pattern in `map/draw_layer.cpp`, then gets an entry in
`types/layer_types.hpp` and a case in `MapWidgetImpl::AddLayer`.

The base map is MapLibre. The list of styles for each provider is in `map/map_provider.cpp`. The
`drawBelow_` entry on a style decides which map lines stay on top of the radar.

## Warnings

`manager/text_event_manager.cpp` collects warning text. `wxdata/.../awips/` decodes the type, polygon,
damage tags and expiry. From there it goes three ways:

- `map/alert_layer.cpp` draws the polygons
- `model/alert_model.cpp` fills the alerts table
- `manager/alert_manager.cpp` plays a sound when a warning covers the chosen location

A confirmed or emergency tornado warning is still the one "Tornado" type, with a tag. There is no separate
layer for it, so it cannot be turned on and off by itself yet.

## Placefiles

`wxdata/.../gr/placefile.cpp` reads the GRLevelX placefile format. `manager/placefile_manager.cpp` downloads
and refreshes them, and the list is saved in `placefiles.json`. A link can contain a private ID, so it stays in
that local file and never goes in the repo.

## Chasers

Spotter Network does not go through placefiles.

1. `wxdata/.../spotter/spotter_network_provider.cpp` downloads positions and reports from the official API.
2. `wxdata/.../spotter/spotter_tracker.cpp` keeps each person's last 3 hours and works out speed and direction.
3. `grui/gr_chaser_manager.cpp` asks once a minute, and holds the team, the selection and who is followed.
4. `grui/gr_chaser_layer.cpp` draws them, `grui/gr_chasers_panel.cpp` lists them, and `FollowChaser()` in
   `grui/gr_main_ui.cpp` moves the map.

The first two have no Qt in them and are tested in `test/source/scwx/spotter/`.

## Storms and the intercept tool

1. `wxdata/.../storm/storm_cells.cpp` reads storms, rotation and hail from the Level 3 tables.
2. `wxdata/.../storm/storm_math.cpp` has the motion and intercept math, `town_list.cpp` the towns, and
   `storm_update.cpp` writes the text.
3. `grui/gr_storm_manager.cpp` gets the products through `RadarProductManager`, for the live time or a past
   one. It holds the selected storm, finds it again after a radar change, and collects its warnings.
4. `grui/gr_storm_layer.cpp` draws it and `grui/gr_intercept_panel.cpp` is the window.

5. `wxdata/.../storm/live_table.cpp` gets hail (NHI) and tornado signatures (NTV) from the Weather Service.
   The archive does not have them.

The layer also draws the hail, rotation and TVS markers. Products are only downloaded while the markers are on,
the window is open or a storm is selected. The first two have no Qt in them and are tested in `test/source/scwx/storm/`.

## Storm reports of the Weather Service

1. `wxdata/.../storm/storm_reports.cpp` downloads and reads Local Storm Reports from the Iowa Environmental
   Mesonet. Tested in `test/source/scwx/storm/`.
2. `grui/gr_report_manager.cpp` keeps them for the live time or a past one, and `grui/gr_report_layer.cpp`
   draws them. Reports from Spotter Network are drawn with the chasers.

## Distance tool

`grui/gr_distance_tool.cpp` holds the one line that every panel shows. `grui/gr_distance_layer.cpp` draws it and
takes the mouse of its panel with an event filter while the tool is on, so `map_widget.cpp` only adds the layer.
Upstream's own drawing panel can measure too, but only distance, one panel at a time and without showing it live.

## Velocity and storm motion

1. `wxdata/.../storm/velocity.cpp` reads velocity out of a sweep, dealiases it and takes a motion out.
2. `wxdata/.../storm/velocity_scan.cpp` makes a copy of the sweep with that velocity, and keeps it while it
   is used.
3. `grui/gr_storm_motion.cpp` holds the motion and the dealias setting, and reads the radar's motion from
   Level 3 `N0S` for every radar on screen.
4. `wxdata/.../storm/rotation.cpp` turns dealiased velocity into normalized rotation (NROT).
5. `view/level2_product_view.cpp` asks for the copy for BV, SRV and NROT (marked `FORK:`).

The first two have no Qt in them and are tested in `test/source/scwx/storm/`.

## Echo tops, VIL, VIL density, MEHS and POSH

1. `wxdata/.../storm/hail.cpp` puts the tilts on a grid and works out VIL, echo top and hail per column.
2. `wxdata/.../storm/column_scan.cpp` makes a sweep out of the result, and keeps it while it is used.
3. `wxdata/.../storm/freezing_level.cpp` reads the 0 and -20 C heights from the radar's hail table or from
   weather balloons.
4. `grui/gr_freezing_level.cpp` picks which of those to use, or the heights set by hand.
5. `view/level2_product_view.cpp` collects all tilts of the scan and shows the result (marked `FORK:`).

The first three have no Qt in them. `hail` and `freezing_level` are tested in `test/source/scwx/storm/`.

## Precipitation type

1. `wxdata/.../grib/` reads GRIB2, the format of NOAA's forecast models.
2. `wxdata/.../storm/precip_type.cpp` downloads the fields, works out one type per place, and makes a copy of
   a sweep with the type in its levels: the original level plus 256 times the number of the type.
3. `grui/gr_precip_types.cpp` keeps the hours that are needed, the setting and the color tables.
4. `view/level2_product_view.cpp` asks for the copy and colors the levels (marked `FORK:`).

The first two have no Qt in them and are tested in `test/source/scwx/storm/precip_type.test.cpp`.

## Custom products

1. `wxdata/.../storm/custom_product.cpp` reads a `.rsl.txt` file and runs it for one column of the scan.
2. `wxdata/.../storm/moment_sweep.cpp` puts the tilts on a grid, and works out KDP from PHI.
3. `wxdata/.../storm/custom_scan.cpp` runs a product for every column and keeps the grids and results.
4. `grui/gr_custom_products.cpp` watches the folder, gives each file one of 16 slots, and makes the color
   tables. The examples are in `scwx-qt/res/fork/custom-products/`.
5. `view/level2_product_view.cpp` collects the tilts and shows the result (marked `FORK:`).

The first three have no Qt in them and are tested in `test/source/scwx/storm/`.

## Data tabs and outlooks

1. `wxdata/.../outlook/geo_shapes.cpp` reads GeoJSON, `outlook.cpp` the outlooks of SPC and of the archive, and
   `bulletins.cpp` the watches and mesoscale discussions with their texts. No Qt in them. Tested in
   `test/source/scwx/outlook/`. `rain_outlook.cpp` and `climate_outlook.cpp` read those of WPC and CPC, and
   `shapefile.cpp` a zipped shapefile, for past rain outlooks and the storms of NHC in `tropics.cpp`.
2. `grui/gr_outlook_manager.cpp` keeps what belongs to the time on screen. It only downloads while the Outlooks
   tab is open, or the outlines are on for the radar maps.
3. `grui/gr_outlook_page.cpp` is the tab, with its map in `grui/gr_outlook_map.cpp`.
4. `grui/gr_bulletin_layer.cpp` draws the outlines on the radar maps.
5. The row of tabs is in `grui/gr_main_ui.cpp`. `SelectTab()` hides the radar maps and panels, and brings them back.

## Color tables

`wxdata/.../common/color_table.cpp` reads `.pal` files, including GR's. The built-in ones are in
`scwx-qt/res/palettes/wct/`, ours (NROT, VILD, MEHS, POSH and the precipitation types) in `scwx-qt/res/palettes/fork/`, and
`settings/palette_settings.cpp` maps each product to a default.

## Settings and saved files

`manager/settings_manager.cpp` reads and writes `settings.json`. Each category is a class in `settings/`.
A category lists its variables with a default and a check, and bad values fall back to the default.

On this PC the folder is `~/wx/box-home/.local/share/Supercell Wx/`:

| File | Holds |
|---|---|
| `settings.json` | Settings, including the map API key |
| `layers.json` | Layer order and visibility |
| `placefiles.json` | Placefile links |
| `radar-presets.json` | Favorite radar sites |
| `location-markers.json` | Saved markers |

None of these belong in the repo.

## Where our code goes

Our own code goes in **`qt/grui/`**, in the namespace `scwx::qt::grui`. (Plain `gr` is taken: upstream
uses it for GR placefiles in `wxdata`.) The rules:

1. New features get new files there.
2. An edit to an upstream file is a hook: a line or two that calls our code. Each one is marked so it can be found:
   ```cpp
   // FORK: short reason
   ```
   `git grep "FORK:"` lists every one. After pulling upstream, check each of them still makes sense.
3. Our settings live in our own category, `gr`, so they never collide with upstream's.
4. Everything new can be turned off and leaves the original behavior in place.

### Which upstream files each milestone needs to touch

| Milestone | Upstream files | Why |
|---|---|---|
| Dark look and GR-style layout | `main/main_window.cpp`, `main/theme.cpp`, `manager/settings_manager.cpp`, `map/map_widget.*`, `map/map_provider.cpp`, `map/overlay_layer.cpp`, `scwx-qt.cmake` | Start our interface, apply the dark theme, save our settings, read values under the cursor |
| Level 2 extras (storm relative velocity, dealiasing, rotation, hail) | `view/level2_product_view.cpp`, `view/radar_product_view.*`, `map/color_table_layer.cpp`, `common/products.*`, `rpg/product_description_block.*`, `rda/digital_radar_data_generic.*` | Let a panel show a product we compute ourselves, read the Nyquist velocity and the radar's storm motion |
| Chasers | `main/main_window.cpp`, `map/map_widget.cpp`, `scwx-qt.cmake`, `wxdata.cmake`, `test.cmake` | Change the radar while following, add the layer |
| Storms and intercept | `map/map_widget.cpp`, `scwx-qt.cmake`, `wxdata.cmake`, `test.cmake` | Add the layer, build in the town list |
| Watches and outlooks | `map/map_widget.cpp`, `scwx-qt.cmake`, `wxdata.cmake`, `test.cmake` | Add the layer |
| New map layers (lightning and others) | `types/layer_types.*`, `model/layer_model.cpp`, `map/map_widget.cpp` | Register the layer |
| Warning options (confirmed and emergency on their own) | `map/alert_layer.cpp` | Filter by tag |

### Pulling upstream

Upstream is the `upstream` remote, branch `develop`. Merge it into a branch, build, and run the app before it
goes anywhere near our own `develop`.
