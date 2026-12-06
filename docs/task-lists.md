# Task lists: rendered pages and the Tasks sleep screen

## Files on the SD card

| Path | Content |
|---|---|
| `/tasks/<listId>.md` | The task list (Markdown checklist). |
| `/tasks/<listId>-<n>.bmp` | Page `n` of the rendered list, 1-bit BMP in the screen orientation of the render (480x800 in portrait on the X4). At most 8 pages. |
| `/tasks/.<listId>.stamp` | One line: `<version> <hash> <fontId> <hideDone> <pages> <orientation>`. Version is `3`. `<orientation>` is the `GfxRenderer::Orientation` of the render. |

## `taskrender` (`src/tasks/TaskRenderer.h`, `src/tasks/TaskRenderer.cpp`)

- `renderToBmps()` draws each page into the framebuffer and writes it with `ScreenshotUtil::saveFramebufferAsBmp()`.
- The task rows use the task font: a built-in Noto Sans reader font (compressed) or an SD card font. An SD card font at a size that the reader font does not use gets its own font id from `SdCardFontSystem::ensureExtraSize()`. The list name and the footer use the UI fonts (not compressed).
- `renderToBmps()` reads `FontDecompressor::missingBitmapCount()` before and after the render. When the count went up, a compressed glyph was not drawn. The function then removes the stamp, logs `TSK ... glyph(s) not drawn`, and returns 0.
- `renderToBmps()` writes the stamp only after a complete render.
- `needsRender()` is true when the stamp is missing, has another version, or names another content hash, font id, hide-done choice, or another orientation than `ScreenOrientation::toRenderer(SETTINGS.orientation)`, or when page 1 is missing.
- `refreshPages()` = `needsRender()` + `renderToBmps()`, with the framebuffer stored around the render. It returns false when a render was necessary and failed.

Callers:

- `TasksActivity::onExit()` (`src/activities/tasks/TasksActivity.cpp`): saves the list and calls `refreshPages()`.
- `TaskListBrowserActivity::exportPages()` (`src/activities/tasks/TaskListBrowserActivity.cpp`): "Export pages"; a false result shows the export failure message.
- `SleepActivity::renderTasksSleepScreen()` (`src/activities/boot_sleep/SleepActivity.cpp`): see below.

## Tasks sleep screen

`SleepActivity::renderTasksSleepScreen()`, for the sleep screen mode `Tasks`:

1. Gets the list from `tasks::sleepListId()`: the list chosen with "Show on sleep screen", else the first list in `/tasks`.
2. Loads the list. When `needsRender()` is true, it calls `renderToBmps()` in the screen orientation (`ScreenOrientation::apply()`), then sets the orientation back. When that returns 0, it calls `FontCacheManager::clearCache()` and calls `renderToBmps()` once more.
3. Draws `/tasks/<listId>-1.bmp`. When the page cannot be opened, it draws the default sleep screen.

The Tasks screen does not show when Quick Resume after timeout is on and the sleep comes from the timeout, or when the device sleeps on the dashboard screen.

## `FontDecompressor::missingBitmapCount()` (`lib/EpdFont/FontDecompressor.h`)

The number of `getBitmap()` calls that returned no bitmap: the hot group or the glyph scratch buffer could not be allocated, the group was not found, or the decompression failed. The count is never reset. Callers compare two values.
