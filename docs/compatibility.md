# What SignalSquirrel 1.x keeps

From 1.0 on, an update within 1.x does not lose your work.

## Surveys

- A survey (`.ssq`) saved by any earlier version opens with the same floor plan, scale,
  measurement points, samples and access point details. `autotests/data/surveys` holds
  the survey written by every published release since 0.2.0, and
  `surveytest::everyPublishedFormatOpens` opens each of them on every build.
- A survey keeps its format version. Older formats are converted when opened (version 1
  stored the mobility domain in reversed byte order) and saved in the current format.
- A survey saved by a newer version than the one you run is refused with the message
  "This survey was saved by a newer version of SignalSquirrel", never opened partly.

- The last hour of the Time Graph is saved with a survey (since 1.0). Older versions open
  such a survey and ignore the Time Graph.

## Settings and history

- The language choice, the Wi-Fi interface, the speed test server and its address, and
  the speed test history survive an update. The upgrade acceptance in the release gate
  gives the previous release these settings and checks that the new version reads all of
  them (`docs/releasing.md`).
- Window layout and panels are kept as KDE stores them; a change in the window may reset
  them once, but never your surveys or measurements.

## What may change

New fields can be added to the survey format; older versions ignore what they do not
know only when the format version stays the same. When a change cannot be read by older
versions, the format version goes up and older versions refuse the file as described
above.
