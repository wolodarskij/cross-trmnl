# Screen orientation

One setting, `SETTINGS.orientation` (`src/CrossPointSettings.h`, label **Screen Orientation**, key `STR_ORIENTATION`), sets the orientation of every screen: Reading Mode, the Home screen, all menus, the text editor, the tasks and the other screens. The values are Portrait (0), Landscape CW (1), Portrait 180° (2) and Landscape CCW (3).

## How to change it

| Where | What it does |
|---|---|
| Home screen, menu row `Screen Orientation: <value>` | Confirm opens a popup with the four orientations. The new orientation applies at once. |
| Home screen, front **Right** + side **Down** pressed together | Next orientation (Portrait → Landscape CW → Portrait 180° → Landscape CCW → Portrait). |
| Home screen, front **Left** + side **Up** pressed together | Previous orientation. |
| Settings → Reader, **Screen Orientation** | Same setting. |
| Reader menu, **Screen Orientation** | Same setting. Home and the menus use the new value after the reader closes. |
| Control center, orientation tile | Same setting. Outside the reader, the screen turns when the control center closes. |
| Reader, long press of a page button while **Long-Press Button Behavior** is **Orientation Change** | Same setting. |

The shortcut uses the logical buttons Left/Right (the front buttons as set in **Remap Front Buttons**) and the side buttons Up/Down. These four logical buttons do not change with the orientation, so the same physical pair always cycles in the same direction. The selection move of the first button of the pair is undone. The buttons of the pair do nothing more until all four buttons are released. At run time, the only other button combination outside scripts is Power + Down (screenshot, `src/main.cpp`).

## Buttons

`MappedInputManager` (`src/MappedInputManager.cpp`) maps the buttons from `renderer.getOrientation()`.

- **Orient Front Buttons** (`frontButtonFollowOrientation`, Settings → Controls → Front buttons) is on by default. Then list navigation (`NavNext` / `NavPrevious`) and the screen directions (`ScreenLeft/Right/Up/Down`) follow the orientation.
  - `CrossPointSettings::fromJson()` sets it to on once for a settings file without the key `frontButtonFollowMigrated`. `toJson()` writes that key, so a later Off of the user stays.
  - Touch boards do not show the setting. Their directions always follow the orientation (`gpio.hasTouch()` in `isNavDirectionSwapped()` and `mapScreenDirection()`).
- **Orient Side Buttons** (`sideButtonFollowOrientation`) is off by default. It swaps the reader page-turn side buttons in landscape.

## Drawing orientation (`lib/GfxRenderer/GfxRenderer.h`)

The themes draw the button hints in Portrait, at the physical buttons (`BaseTheme::drawButtonHints()`, `LyraTheme::drawButtonHints()`, `RoundedRaffTheme::drawButtonHints()`). They use `setDrawOrientation()`:

- `setOrientation(o)`: sets the drawing transform and the value that `getOrientation()` returns.
- `setDrawOrientation(o)`: sets only the drawing transform. `getOrientation()` keeps the screen orientation, which the loop task reads for input mapping while the render task draws. `getScreenWidth()`, `getScreenHeight()` and `getOrientedViewableTRBL()` follow the drawing transform.

`DashboardActivity::render()` also uses `setDrawOrientation()` for the image draw and its refresh.

## Layout

The button hints stay at the physical buttons. `UITheme::getScreenSafeArea(renderer, true)` (`src/components/UITheme.cpp`) is the screen area outside the hint band: the band is at the bottom in Portrait, on the left in Landscape CW, at the top in Portrait 180° and on the right in Landscape CCW.

- `UITheme::getHeaderRect(renderer, true)`: the header band. Every screen header uses it. `drawHeader()` adds the bezel inset to it.
- Content below the header starts at `safe.y + metrics.topPadding + metrics.headerHeight`.
- `UITheme::getSafeInsets(renderer, headerBand, extraBottom)`: the `UiScreen` content margins in the safe area. `headerBand` is above the content, `extraBottom` below it, the hint band on its side.

Screen details:

- File transfer in hotspot mode (`CrossPointWebServerActivity::renderServerRunning()`): in landscape the Wi-Fi QR block and the URL QR block sit side by side, with each caption below its code and each title cut to the half width. In portrait they stack, with the caption on the right of the code.
- Text editor (`TextEditorActivity`): the wrap width and the rows per page come from the safe area.
- Keyboard (`KeyboardEntryActivity`): the text field and the keys lie in the safe area.
- Script run (`ScriptRunActivity::drawMemoryReport()`): the memory strip lies at the top of the safe area and returns the y below it.

## Home screen (`src/activities/home/HomeActivity.cpp`, `HomeActivity.h`)

- Menu order: [Continue Reading], Browse Files, Library, [Plugins or OPDS], File Transfer, [Dashboard], [Scripts], [Tasks], Text Editor, **Screen Orientation**, Settings. `HomeMenuItem::ORIENTATION` (`src/activities/ActivityManager.h`) is the row. `menuItemToIndex()` and `indexToMenuItem()` hold its place.
- `onOrientationOpen()`: shows `orientationPopup` (`OptionPopup`) with `kOrientationLabels`.
- `changeOrientation()`: under the render lock, returns when the orientation is current (`ScreenOrientation::isCurrent()`). Else it frees the cover snapshot, calls `ScreenOrientation::set()`, moves the selection off hidden covers and asks for a half refresh.
- `render()` draws the menu with the selection moved off hidden covers, also before `loop()` clamps it.
- `orientationLabel` is a 128-byte member that holds the row text.
- `handleOrientationShortcut()`: the button pairs above.
- `coversHidden()`: true for the list Home in landscape. Then the cover row is not drawn and its covers are not loaded, the menu starts below the header and uses the full height, and `firstSelectableIndex()` skips the cover entries. Back still opens the last book. The Cover Grid home (PSRAM boards) keeps its own landscape layout and has no Screen Orientation entry; the shortcut and the control center work there.
- The cover snapshot records the orientation (`coverBufferOrientation`). A snapshot of another orientation is freed, not pasted.
- The row icon is `RotateIcon` (`src/components/icons/rotate.h`, `UIIcon::Rotate`), drawn by the Lyra themes. It is the Lucide `refresh-cw` bitmap of `listIcons.h`, pre-rotated for `GfxRenderer::drawIcon()`.

## `ScreenOrientation` (`src/util/ScreenOrientation.h`)

| Function | Does |
|---|---|
| `toRenderer(value)` | Setting value → `GfxRenderer::Orientation`. `ReaderUtils::applyOrientation()` uses it. |
| `apply(renderer)` | Sets the renderer to the saved orientation. |
| `isCurrent(renderer, value)` | True when the value is saved and applied. |
| `set(renderer, value)` | Saves a new value (`SETTINGS.saveToFile()`) and applies it. Returns false when nothing changed. |
| `next(value)`, `previous(value)` | The next and previous of the four values. |
| `forImage(landscapeImage)` | Orientation for a full-screen image. A portrait image renders in Portrait 180° when that is the screen orientation, else in Portrait. A landscape image renders in Landscape CW when that is the screen orientation, else in Landscape CCW. |

Users:

- `src/main.cpp` `setup()`: `apply()` after `SETTINGS.loadFromFile()`.
- `ReaderActivity::onExit()` (`src/activities/reader/ReaderActivity.cpp`): `apply()`.
- `XtcReaderActivity::applyInitialOrientation()`: `forImage(false)`. XTC pages are pre-rendered for portrait.
- `FrontlightPanelActivity` (`src/activities/util/FrontlightPanelActivity.cpp`): the orientation tile uses `next()`; `onExit()` calls `apply()` when no reader is on the activity stack.
- `SleepActivity` (`src/activities/boot_sleep/SleepActivity.cpp`): the "Entering sleep" popup uses `apply()`. The sleep images use `forImage()`: covers, custom images, the dashboard image and the task page. A stale task page renders in the screen orientation before it shows.
- `DashboardActivity::render()` (`src/activities/dashboard/DashboardActivity.cpp`): the dashboard image uses `forImage()` through `setDrawOrientation()`.
- `HomeActivity`: `isCurrent()`, `set()`, `next()`, `previous()`.
- `TaskRenderer::needsRender()`: `toRenderer()`.

Task pages (`src/tasks/TaskRenderer.cpp`, see `docs/task-lists.md`): the stamp holds the orientation of the render, so the pages render again after an orientation change.
