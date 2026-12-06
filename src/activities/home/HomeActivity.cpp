#include "HomeActivity.h"

#include <Bitmap.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Memory.h>
#include <Txt.h>
#include <Utf8.h>
#include <Xtc.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <vector>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "OpdsServerStore.h"
#include "RecentBooksStore.h"
#include "activities/RenderLock.h"
#include "activities/editor/TextEditorActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/BookProgress.h"
#include "util/ScreenOrientation.h"

namespace {
// Index = CrossPointSettings::ORIENTATION value.
constexpr StrId kOrientationLabels[] = {StrId::STR_PORTRAIT, StrId::STR_LANDSCAPE_CW, StrId::STR_ORIENTATION_INVERTED,
                                        StrId::STR_LANDSCAPE_CCW};
static_assert(std::size(kOrientationLabels) == CrossPointSettings::ORIENTATION_COUNT, "orientation labels");
}  // namespace

int HomeActivity::getMenuItemCount() const {
  // File Browser, Library, File transfer, Text editor, Orientation, Settings,
  // plus the optional Dashboard, Scripts and Tasks entries (Features.h).
  int count = 6 + (CROSSPOINT_FEATURE_DASHBOARD_ANY ? 1 : 0) + (CROSSPOINT_FEATURE_LUA ? 1 : 0) +
              (CROSSPOINT_FEATURE_TASKS ? 1 : 0);
  if (!recentBooks.empty()) {
    count += recentBooks.size();
  }
  if (slotItem() != HomeMenuItem::NONE) {
    count++;
  }
  return count;
}

void HomeActivity::loadRecentBooks(int maxBooks) {
  recentBooks.clear();
  const auto& books = RECENT_BOOKS.getBooks();
  recentBooks.reserve(coverGridUi ? maxBooks : std::min(static_cast<int>(books.size()), maxBooks));

  for (const RecentBook& book : books) {
    // Limit to maximum number of recent books
    if (recentBooks.size() >= maxBooks) {
      break;
    }

    // Skip if file no longer exists
    if (RecentBooksStore::isMissing(book)) {
      continue;
    }

    recentBooks.push_back(book);
  }
}

void HomeActivity::fillCoverGridFromLibrary() {
  if (recentBooks.size() >= CoverGridHomeUi::MAX_BOOKS) return;
  // Keep the index and record together off the task stack; reuse for every row.
  struct LibraryReader {
    library::LibraryIndexFile index;
    library::ClixRecord record;
  };
  auto reader = makeUniqueNoThrow<LibraryReader>();
  if (!reader) {
    LOG_ERR("HOME", "OOM: library index");
    return;
  }
  auto& index = reader->index;
  auto& record = reader->record;
  if (!index.open(library::libraryIndexPath())) {
    index.close();
    GUI.drawPopup(renderer, tr(STR_LIBRARY_REBUILDING));
    library::BuildStats stats;
    if (!library::buildLibraryIndex("/", stats, SETTINGS.libraryUseMetadata != 0) ||
        !index.open(library::libraryIndexPath())) {
      LOG_ERR("HOME", "Cannot populate cover grid from library");
      return;
    }
  }
  for (uint16_t row = 0; row < index.bookCount() && recentBooks.size() < CoverGridHomeUi::MAX_BOOKS; ++row) {
    RecentBook book;
    if (!index.readRecord(index.ordinalForRow(library::SortOrder::RecentDesc, row), record) ||
        !index.readPath(record, book.path))
      continue;
    if (std::any_of(recentBooks.begin(), recentBooks.end(),
                    [&](const RecentBook& existing) { return existing.path == book.path; }) ||
        RecentBooksStore::isMissing(book))
      continue;
    if (!index.readTitle(record, book.title) && !index.readName(record, book.title)) continue;
    index.readAuthor(record, book.author);
    if (index.ioFailed()) break;
    recentBooks.push_back(std::move(book));
  }
}

void HomeActivity::resolveGridCoverPaths() {
  for (auto& book : recentBooks) {
    if (!book.coverBmpPath.empty()) continue;
    // Constructors only derive cache paths; no metadata parsing or image generation.
    // Keep these large objects off the task stack and release each before the next book.
    if (FsHelpers::hasReflowableBookExtension(book.path)) {
      auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
      if (!epub) {
        LOG_ERR("HOME", "OOM: EPUB thumbnail path");
        continue;
      }
      book.coverBmpPath = epub->getThumbBmpPath();
    } else if (FsHelpers::hasXtcExtension(book.path)) {
      auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
      if (!xtc) {
        LOG_ERR("HOME", "OOM: XTC thumbnail path");
        continue;
      }
      book.coverBmpPath = xtc->getThumbBmpPath();
    }
  }
}

void HomeActivity::loadGridCover(RecentBook& book, int height, bool& showingLoading, Rect& popupRect) {
  if (!book.coverBmpPath.empty() && Storage.exists(UITheme::getCoverThumbPath(book.coverBmpPath, height).c_str()))
    return;

  const auto showLoadingOnce = [&] {
    if (showingLoading) return;
    showingLoading = true;
    popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
    GUI.fillPopupProgress(renderer, popupRect, 0);
  };

  // Only one parser lives at a time; EPUB/XTC objects exceed the stack budget.
  if (FsHelpers::hasReflowableBookExtension(book.path)) {
    auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
    if (!epub) {
      LOG_ERR("HOME", "OOM: cover EPUB");
      return;
    }
    book.coverBmpPath = epub->getThumbBmpPath();
    const auto thumbPath = epub->getThumbBmpPath(height);
    if (Storage.exists(thumbPath.c_str())) return;

    const bool isTextBook = Txt::isTxtOrMd(book.path);
    const auto companionCover = isTextBook ? Txt::findCompanionCoverImage(book.path) : std::string();
    if (isTextBook && companionCover.empty()) {
      book.coverBmpPath.clear();
      return;
    }

    showLoadingOnce();
    if (isTextBook) {
      epub->setupCacheDir();
      if (Txt::convertCoverImageToBmp(companionCover, thumbPath, height)) return;
    } else if (epub->generateThumbBmpFromSource(height)) {
      return;
    }
  } else if (FsHelpers::hasXtcExtension(book.path)) {
    auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
    if (!xtc) {
      LOG_ERR("HOME", "OOM: cover XTC");
      return;
    }
    book.coverBmpPath = xtc->getThumbBmpPath();
    if (Storage.exists(xtc->getThumbBmpPath(height).c_str())) return;
    if (xtc->load()) {
      showLoadingOnce();
      if (xtc->generateThumbBmp(height)) return;
    }
  }
  book.coverBmpPath.clear();
}

void HomeActivity::loadRecentCovers(int coverHeight) {
  recentsLoading = true;
  bool showingLoading = false;
  Rect popupRect;

  int progress = 0;
  for (RecentBook& book : recentBooks) {
    // The cover grid shares one slot size; generating at any other height
    // would rescale the dithered thumb at draw time and alias badly.
    const int thumbHeight = coverGridUi ? coverGridUi->thumbHeightFor() : coverHeight;
    if (coverGridUi) {
      loadGridCover(book, thumbHeight, showingLoading, popupRect);
      ++progress;
      if (showingLoading) GUI.fillPopupProgress(renderer, popupRect, progress * 100 / recentBooks.size());
      continue;
    }
    if (!book.coverBmpPath.empty()) {
      std::string coverPath = UITheme::getCoverThumbPath(book.coverBmpPath, thumbHeight);
      if (!Storage.exists(coverPath.c_str())) {
        // If epub/txt/md, try to load the metadata for title/author and cover
        if (FsHelpers::hasReflowableBookExtension(book.path)) {
          Epub epub(book.path, "/.crosspoint");
          // Skip loading css since we only need metadata here
          const bool cacheLoaded = epub.load(false, true);

          // Try to generate thumbnail image for Continue Reading card
          if (!showingLoading) {
            showingLoading = true;
            popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
          }
          GUI.fillPopupProgress(renderer, popupRect, 10 + progress * (90 / recentBooks.size()));
          // Without a book cache (e.g. after "Delete Book Cache") there is no cached metadata,
          // so read the cover location straight from the EPUB.
          bool success =
              cacheLoaded ? epub.generateThumbBmp(thumbHeight) : epub.generateThumbBmpFromSource(thumbHeight);
          if (!success) {
            RECENT_BOOKS.updateBook(book.path, book.title, book.author, "");
            book.coverBmpPath = "";
          }
          coverRendered = false;
          requestUpdate();
        } else if (FsHelpers::hasXtcExtension(book.path)) {
          // Handle XTC file
          Xtc xtc(book.path, "/.crosspoint");
          if (xtc.load()) {
            // Try to generate thumbnail image for Continue Reading card
            if (!showingLoading) {
              showingLoading = true;
              popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
            }
            GUI.fillPopupProgress(renderer, popupRect, 10 + progress * (90 / recentBooks.size()));
            bool success = xtc.generateThumbBmp(thumbHeight);
            if (!success) {
              RECENT_BOOKS.updateBook(book.path, book.title, book.author, "");
              book.coverBmpPath = "";
            }
            coverRendered = false;
            requestUpdate();
          }
        }
      }
    }
    progress++;
  }

  recentsLoaded = true;
  recentsLoading = false;
}

void HomeActivity::onEnter() {
  Activity::onEnter();

  hasOpdsServers = OPDS_STORE.hasServers();
  // Plugin System is the global opt-in. Once enabled, expose the Plugins entry
  // even when no SD plugins are installed yet so Plugin Hub can be installed
  // from inside the Plugins screen (or users can sideload plugins manually).
  hasPlugins = SETTINGS.pluginsEnabled != 0;

  const auto& metrics = UITheme::getInstance().getMetrics();
  if (UITheme::getInstance().hasCoverGridHome()) {
    // Screen-lifetime interaction tables and component properties exceed the stack budget.
    coverGridUi = makeUniqueNoThrow<CoverGridHomeUi>(renderer);
    if (!coverGridUi) LOG_ERR("HOME", "OOM: cover grid UI; using standard home");
  }
  loadRecentBooks(coverGridUi ? CoverGridHomeUi::MAX_BOOKS : metrics.homeRecentBooksCount);
  hasContinueReading = !recentBooks.empty();
  if (coverGridUi) {
    fillCoverGridFromLibrary();
    resolveGridCoverPaths();
    const HomeMenuItem slot = slotItem();
    coverGridUi->begin(recentBooks,
                       slot == HomeMenuItem::PLUGINS        ? CoverGridHomeUi::SlotTab::PLUGINS
                       : slot == HomeMenuItem::OPDS_BROWSER ? CoverGridHomeUi::SlotTab::OPDS
                                                            : CoverGridHomeUi::SlotTab::NONE,
                       hasContinueReading);
  } else if (hasContinueReading &&
             (SETTINGS.uiTheme == CrossPointSettings::LYRA || SETTINGS.uiTheme == CrossPointSettings::COVER_GRID)) {
    continueReadingProgress = loadBookProgress(recentBooks.front().path);
  }

  const auto base = static_cast<int>(recentBooks.size());
  selectorIndex = initialMenuItem == HomeMenuItem::NONE ? 0 : base + menuItemToIndex(initialMenuItem, slotItem());
  selectorIndex = std::max(selectorIndex, firstSelectableIndex());

  // Trigger first update
  requestUpdate();
}

void HomeActivity::onExit() {
  Activity::onExit();

  coverGridUi.reset();

  // Free the stored cover buffer if any
  freeCoverBuffer();
}

bool HomeActivity::storeCoverBuffer() {
  // render() must have already set the cover rect; without it we'd be back to
  // cloning the whole framebuffer.
  if (coverRectW <= 0 || coverRectH <= 0) return false;
  freeCoverBuffer();
  const size_t needed = renderer.getRegionByteSize(coverRectX, coverRectY, coverRectW, coverRectH);
  if (needed == 0) return false;
  coverBuffer = static_cast<uint8_t*>(malloc(needed));
  if (!coverBuffer) {
    LOG_ERR("HOME", "OOM: cover buffer (%u bytes)", (unsigned)needed);
    return false;
  }
  coverBufferSize = needed;
  coverBufferInverted = display.isInverted();
  coverBufferOrientation = renderer.getOrientation();
  if (!renderer.copyRegionToBuffer(coverRectX, coverRectY, coverRectW, coverRectH, coverBuffer, coverBufferSize)) {
    free(coverBuffer);
    coverBuffer = nullptr;
    coverBufferSize = 0;
    return false;
  }
  return true;
}

bool HomeActivity::restoreCoverBuffer() {
  if (!coverBuffer || coverRectW <= 0 || coverRectH <= 0) return false;
  return renderer.copyBufferToRegion(coverRectX, coverRectY, coverRectW, coverRectH, coverBuffer, coverBufferSize);
}

void HomeActivity::freeCoverBuffer() {
  if (coverBuffer) {
    free(coverBuffer);
    coverBuffer = nullptr;
  }
  coverBufferSize = 0;
  coverBufferStored = false;
}

void HomeActivity::loop() {
  if (orientationPopup.isActive()) {
    orientationPopup.handleInput(mappedInput, [this] { requestUpdate(); });
    return;
  }
  if (handleOrientationShortcut()) return;

  const int menuCount = getMenuItemCount();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int firstIndex = firstSelectableIndex();
  if (selectorIndex < firstIndex) selectorIndex = firstIndex;
  const auto nextSelectable = [firstIndex, menuCount](const int index) {
    return firstIndex + ButtonNavigator::nextIndex(index - firstIndex, menuCount - firstIndex);
  };
  const auto previousSelectable = [firstIndex, menuCount](const int index) {
    return firstIndex + ButtonNavigator::previousIndex(index - firstIndex, menuCount - firstIndex);
  };

  auto activateSelection = [this] {
    if (selectorIndex < recentBooks.size()) {
      onRecentBookSelected(recentBooks[selectorIndex].path);
      return;
    }
    const int menuIndex = selectorIndex - static_cast<int>(recentBooks.size());
    switch (indexToMenuItem(menuIndex, slotItem())) {
      case HomeMenuItem::FILE_BROWSER:
        onFileBrowserOpen();
        break;
      case HomeMenuItem::LIBRARY:
        onLibraryOpen();
        break;
      case HomeMenuItem::PLUGINS:
        onPluginsOpen();
        break;
      case HomeMenuItem::OPDS_BROWSER:
        onOpdsBrowserOpen();
        break;
      case HomeMenuItem::FILE_TRANSFER:
        onFileTransferOpen();
        break;
      case HomeMenuItem::DASHBOARD:
        onDashboardOpen();
        break;
      case HomeMenuItem::SCRIPTS:
        onScriptsOpen();
        break;
      case HomeMenuItem::TASKS:
        onTasksOpen();
        break;
      case HomeMenuItem::TEXT_EDITOR:
        onTextEditorOpen();
        break;
      case HomeMenuItem::ORIENTATION:
        onOrientationOpen();
        break;
      case HomeMenuItem::SETTINGS_MENU:
        onSettingsOpen();
        break;
      default:
        break;
    }
  };

  // Cover grid home splits navigation by button group (see below); the flat
  // next/previous cycle is for the classic list home only.
  if (!coverGridUi) {
    buttonNavigator.onNext([this, &nextSelectable] {
      selectorIndex = nextSelectable(selectorIndex);
      requestUpdate();
    });

    buttonNavigator.onPrevious([this, &previousSelectable] {
      selectorIndex = previousSelectable(selectorIndex);
      requestUpdate();
    });
  }

  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Up) {
    selectorIndex = nextSelectable(selectorIndex);
    requestUpdate();
    return;
  }
  if (swipe == MappedInputManager::SwipeDir::Down) {
    selectorIndex = previousSelectable(selectorIndex);
    requestUpdate();
    return;
  }

  // Back is otherwise unused on the home menu: open the most recently read
  // book directly (recentBooks is most-recent-first and already pruned of
  // files missing from the SD card).
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) && hasContinueReading && !recentBooks.empty()) {
    onRecentBookSelected(recentBooks[0].path);
    return;
  }

  if (coverGridUi) {
    const int touched = coverGridUi->selectedAction(mappedInput);
    if (touched >= 0 && touched < menuCount) {
      selectorIndex = touched;
      activateSelection();
      return;
    }
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      activateSelection();
      return;
    }
    // Side page buttons walk the covers, front Left/Right walk the tabs
    // (selectorIndex is flat: books first, then the tab items). A press while
    // selection sits in the other band jumps into this band first.
    const int bookCount = static_cast<int>(recentBooks.size());
    const auto cycleBand = [this](const int base, const int count, const int dir) {
      if (count <= 0) return;
      int idx = selectorIndex - base;
      if (idx < 0 || idx >= count) {
        idx = dir > 0 ? 0 : count - 1;
      } else {
        idx = (idx + count + dir) % count;
      }
      selectorIndex = base + idx;
      requestUpdate();
    };
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Up},
                                         [&cycleBand, bookCount] { cycleBand(0, bookCount, -1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Down},
                                         [&cycleBand, bookCount] { cycleBand(0, bookCount, +1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left}, [this, &cycleBand] {
      const int bookCount = static_cast<int>(recentBooks.size());
      cycleBand(bookCount, getMenuItemCount() - bookCount, -1);
    });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right}, [this, &cycleBand] {
      const int bookCount = static_cast<int>(recentBooks.size());
      cycleBand(bookCount, getMenuItemCount() - bookCount, +1);
    });
    return;
  }

  // Match the rendered cover row, which lays tiles inside the safe area
  // (origin safe.x + contentSidePadding, span safe.width). Screen-relative
  // coordinates would offset the touch targets from the drawn covers on
  // bezel-inset panels (EEGO A4).
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true);
  const int top = safe.y - UITheme::getInstance().getContentArea(renderer).y;
  const bool hideCovers = coversHidden();
  const int coverColumnCount = std::max(1, metrics.homeRecentBooksCount);
  const int recentCount = hideCovers ? 0 : std::min(static_cast<int>(recentBooks.size()), coverColumnCount);
  const int coverColumnWidth = (safe.width - 2 * metrics.contentSidePadding) / coverColumnCount;
  int touchedBook = -1;
  const auto coverTouch = mappedInput.colTouch(
      touchedBook, safe.x + metrics.contentSidePadding, coverColumnWidth, recentCount, top + metrics.homeTopPadding,
      top + metrics.homeTopPadding + metrics.homeCoverTileHeight, coverColumnWidth);
  if (coverTouch != MappedInputManager::RowTouch::None) {
    if (coverTouch == MappedInputManager::RowTouch::Down) {
      if (selectorIndex != touchedBook) {
        selectorIndex = touchedBook;
        requestUpdate();
      }
    } else {
      selectorIndex = touchedBook;
      haptic_feedback::touchAction();
      activateSelection();
    }
    return;
  }

  const int menuTop =
      top + metrics.homeTopPadding + (hideCovers ? 0 : metrics.homeCoverTileHeight) + metrics.homeMenuTopOffset;
  const int renderedMenuCount =
      menuCount - (metrics.homeContinueReadingInMenu ? 0 : static_cast<int>(recentBooks.size()));
  int menuRow = -1;
  // Row height from the theme, not the metrics table: RoundedRaff draws
  // font-derived rows and the touch grid must match the visuals exactly.
  const int menuRowHeight = GUI.getMenuRowHeight(renderer);
  const auto menuTouch = mappedInput.rowTouch(menuRow, menuTop, menuRowHeight + metrics.menuSpacing, renderedMenuCount,
                                              safe.x, safe.x + safe.width, menuRowHeight);
  if (menuTouch != MappedInputManager::RowTouch::None) {
    const int touchedIndex =
        metrics.homeContinueReadingInMenu ? menuRow : menuRow + static_cast<int>(recentBooks.size());
    if (menuTouch == MappedInputManager::RowTouch::Down) {
      if (selectorIndex != touchedIndex) {
        selectorIndex = touchedIndex;
        requestUpdate();
      }
    } else {
      selectorIndex = touchedIndex;
      haptic_feedback::touchAction();
      activateSelection();
    }
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateSelection();
  }
}

void HomeActivity::render(RenderLock&&) {
  if (orientationPopup.processRender(renderer, mappedInput)) return;

  const auto& metrics = UITheme::getInstance().getMetrics();
  // Content columns clear the bezel insets on rounded panels and the button
  // hints in every orientation. The header self-insets in drawHeader, so only
  // the cover/menu need the bezel inset here.
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true);
  // Offset of the safe area below the content top: the hint band in Portrait 180°.
  const int top = safe.y - UITheme::getInstance().getContentArea(renderer).y;
  const bool hideCovers = coversHidden();
  // loop() clamps the selection too; an orientation change under the control
  // center reaches render() first.
  const int selectedIndex = std::max(selectorIndex, firstSelectableIndex());

  renderer.clearScreen();
  if (coverGridUi) {
    const auto drawGrid = [&] {
      renderer.clearScreen();
      coverGridUi->setSelection(selectorIndex);
      UITheme::getInstance().drawCoverGridHome(*coverGridUi);
      // Front Left/Right walk the tabs, so their hints read Left/Right; the
      // side page buttons (unhinted) walk the covers.
      const auto labels = mappedInput.mapLabels(hasContinueReading ? tr(STR_RESUME) : "", tr(STR_SELECT),
                                                tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
      GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    };
    drawGrid();
    // Slot heights are recorded during the draw above; a change (first layout
    // pass, orientation switch) means the paths must point at those sizes and
    // any missing thumbs must be generated. Resolve the covers before the
    // panel is touched and redraw into the framebuffer, so Home paints once
    // instead of three e-ink refreshes (placeholder, placeholder, covers).
    if (coverGridUi->takeThumbHeightChanged()) {
      coverGridUi->refreshCoverPaths();
      recentsLoaded = false;
    }
    if (!recentsLoaded && !recentsLoading) {
      loadRecentCovers(CoverGridHomeUi::THUMB_HEIGHT);
      coverGridUi->refreshCoverPaths();
      drawGrid();
      if (coverGridUi->takeThumbHeightChanged()) {
        coverGridUi->refreshCoverPaths();
        recentsLoaded = false;
        requestUpdate();
      }
    }
    renderer.displayBuffer(cleanInitialRefresh && !firstRenderDone ? HalDisplay::HALF_REFRESH
                                                                   : HalDisplay::FAST_REFRESH);
    firstRenderDone = true;
    return;
  }
  // A cover snapshot from the other output polarity holds the other byte form (night mode keeps images pre-inverted so
  // they stay positive): pasting it back after a theme switch showed the cover as a negative. Redraw it instead.
  // A snapshot from another orientation (control center, reader) maps to another place.
  if (coverBufferStored && (coverBufferInverted != display.isInverted() ||
                            coverBufferOrientation != renderer.getOrientation() || hideCovers)) {
    freeCoverBuffer();
    coverRendered = false;
  }
  bool bufferRestored = !hideCovers && coverRendered && coverBufferStored && restoreCoverBuffer();

  // Band spans topPadding..homeTopPadding: the cover tile starts at the fixed
  // homeTopPadding, so the height must shrink by topPadding or the band (and a
  // centered title, e.g. RoundedRaff's book title) sinks into the tile.
  // Home is the stack root: no back button in its header.
  Rect headerRect = UITheme::getInstance().getHeaderRect(renderer, true);
  headerRect.height = metrics.homeTopPadding - metrics.topPadding;
  GUI.drawHeader(renderer, headerRect,
                 metrics.homeContinueReadingInMenu && !recentBooks.empty() ? recentBooks[0].title.c_str() : nullptr,
                 nullptr, false);

  if (!hideCovers) {
    // Record the tile rect so storeCoverBuffer (called from the theme) knows
    // which sub-region of the framebuffer to snapshot. ~16 KB in Portrait
    // instead of the 48 KB full framebuffer the previous bind captured.
    coverRectX = safe.x;
    coverRectY = top + metrics.homeTopPadding;
    coverRectW = safe.width;
    coverRectH = metrics.homeCoverTileHeight;

    GUI.drawRecentBookCover(renderer, Rect{coverRectX, coverRectY, coverRectW, coverRectH}, recentBooks, selectorIndex,
                            coverRendered, coverBufferStored, bufferRestored,
                            std::bind(&HomeActivity::storeCoverBuffer, this), continueReadingProgress);
  }

  // Build menu items dynamically. Order must match menuItemToIndex /
  // indexToMenuItem in the header, and menuIcons must stay index-aligned with
  // menuItems: drawButtonMenu indexes both by row.
  std::vector<const char*> menuItems;
  std::vector<UIIcon> menuIcons;
  menuItems.reserve(12);
  menuIcons.reserve(12);
  menuItems.push_back(tr(STR_BROWSE_FILES));
  menuIcons.push_back(Folder);
  menuItems.push_back(tr(STR_LIBRARY));
  menuIcons.push_back(Library);
  menuItems.push_back(tr(STR_FILE_TRANSFER));
  menuIcons.push_back(Transfer);
#if CROSSPOINT_FEATURE_DASHBOARD_ANY
  menuItems.push_back(tr(STR_DASHBOARD));
  menuIcons.push_back(Dashboard);
#endif
#if CROSSPOINT_FEATURE_LUA
  menuItems.push_back(tr(STR_SCRIPTS));
  menuIcons.push_back(Script);
#endif
#if CROSSPOINT_FEATURE_TASKS
  menuItems.push_back(tr(STR_TASKS));
  menuIcons.push_back(Tasks);
#endif
  menuItems.push_back(tr(STR_TEXT_EDITOR));
  menuIcons.push_back(Editor);
  snprintf(orientationLabel, sizeof(orientationLabel), "%s: %s", tr(STR_ORIENTATION),
           I18N.get(kOrientationLabels[SETTINGS.orientation % CrossPointSettings::ORIENTATION_COUNT]));
  menuItems.push_back(orientationLabel);
  menuIcons.push_back(Rotate);
  menuItems.push_back(tr(STR_SETTINGS_TITLE));
  menuIcons.push_back(Settings);

  if (slotItem() != HomeMenuItem::NONE) {
    menuItems.insert(menuItems.begin() + 2, hasPlugins ? tr(STR_PLUGINS) : tr(STR_OPDS_BROWSER));
    menuIcons.insert(menuIcons.begin() + 2, hasPlugins ? Plugins : Book);
  }

  if (metrics.homeContinueReadingInMenu && !recentBooks.empty()) {
    // Insert Continue Reading at the top if enabled in theme
    menuItems.insert(menuItems.begin(), tr(STR_CONTINUE_READING));
    menuIcons.insert(menuIcons.begin(), Book);
  }

  // The menu owns everything between the cover tile and the button hints;
  // entries that do not fit are scrolled into view by drawButtonMenu. (The
  // old height used headerHeight in place of the cover tile, which handed the
  // themes a rect reaching far below the screen, so they never scrolled and
  // the last rows were simply drawn off-screen.)
  const int menuTop =
      top + metrics.homeTopPadding + (hideCovers ? 0 : metrics.homeCoverTileHeight) + metrics.homeMenuTopOffset;
  const int menuHeight = safe.y + safe.height - menuTop - metrics.verticalSpacing;
  GUI.drawButtonMenu(
      renderer, Rect{safe.x, menuTop, safe.width, menuHeight}, static_cast<int>(menuItems.size()),
      metrics.homeContinueReadingInMenu ? selectedIndex : selectedIndex - static_cast<int>(recentBooks.size()),
      [&menuItems](int index) { return std::string(menuItems[index]); },
      [&menuIcons](int index) { return menuIcons[index]; });

  const auto labels = mappedInput.mapLabels(recentBooks.empty() ? "" : tr(STR_RESUME), tr(STR_SELECT), tr(STR_DIR_UP),
                                            tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  renderer.displayBuffer(cleanInitialRefresh && !firstRenderDone ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);

  firstRenderDone = true;
  // Hidden covers load when the screen turns back to portrait.
  if (!recentsLoaded && !recentsLoading && !hideCovers) {
    recentsLoading = true;
    const int themeThumbHeight = GUI.homeCoverThumbHeight(renderer);
    loadRecentCovers(themeThumbHeight > 0 ? themeThumbHeight : metrics.homeCoverHeight);
  }
}

void HomeActivity::onRecentBookSelected(const std::string& path) { activityManager.goToReader(path); }

void HomeActivity::onFileBrowserOpen() { activityManager.goToFileBrowser(); }

void HomeActivity::onLibraryOpen() { activityManager.goToLibrary(); }

void HomeActivity::onTextEditorOpen() {
  // Pick a .txt/.md (or the "+ New text file" row, which returns the directory
  // with a trailing '/'), then open the editor. A new file gets its name from
  // the on-screen keyboard and is created on the editor's first save.
  startActivityForResult(
      std::make_unique<FileBrowserActivity>(renderer, mappedInput, "/", FileBrowserActivity::Mode::PickText),
      [this](const ActivityResult& result) {
        if (result.isCancelled) {
          requestUpdate();
          return;
        }
        const std::string path = std::get<FilePathResult>(result.data).path;
        if (!path.empty() && path.back() == '/') {
          startActivityForResult(
              std::make_unique<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_FILE_NAME), "", 64),
              [this, path](const ActivityResult& nameResult) {
                if (nameResult.isCancelled) {
                  requestUpdate();
                  return;
                }
                char sanitized[128];
                FsHelpers::sanitizePathComponentForFat32(std::get<KeyboardResult>(nameResult.data).text.c_str(),
                                                         sanitized, sizeof(sanitized));
                std::string name{sanitized};
                if (name.empty()) {
                  requestUpdate();
                  return;
                }
                if (!FsHelpers::hasTxtExtension(name) && !FsHelpers::hasMarkdownExtension(name)) {
                  name += ".txt";
                }
                startActivityForResult(std::make_unique<TextEditorActivity>(renderer, mappedInput, path + name),
                                       [this](const ActivityResult&) { requestUpdate(); });
              });
          return;
        }
        startActivityForResult(std::make_unique<TextEditorActivity>(renderer, mappedInput, path),
                               [this](const ActivityResult&) { requestUpdate(); });
      });
}

void HomeActivity::onTasksOpen() { activityManager.goToTasks(); }

void HomeActivity::onSettingsOpen() { activityManager.goToSettings(); }

void HomeActivity::onFileTransferOpen() { activityManager.goToFileTransfer(); }

void HomeActivity::onOpdsBrowserOpen() { activityManager.goToBrowser(); }

void HomeActivity::onDashboardOpen() { activityManager.goToDashboard(); }

void HomeActivity::onScriptsOpen() { activityManager.goToScripts(); }

void HomeActivity::onPluginsOpen() { activityManager.goToPlugins(); }

void HomeActivity::onOrientationOpen() {
  orientationPopup.show(StrId::STR_ORIENTATION, kOrientationLabels, static_cast<int>(std::size(kOrientationLabels)),
                        SETTINGS.orientation % CrossPointSettings::ORIENTATION_COUNT,
                        [this](const int index) { changeOrientation(static_cast<uint8_t>(index)); });
  requestUpdate();
}

void HomeActivity::changeOrientation(const uint8_t orientation) {
  {
    RenderLock lock(*this);
    if (ScreenOrientation::isCurrent(renderer, orientation)) return;
    // The cover snapshot holds the old layout. Free it before the settings save.
    freeCoverBuffer();
    coverRendered = false;
    ScreenOrientation::set(renderer, orientation);
    selectorIndex = std::max(selectorIndex, firstSelectableIndex());
    // A fast refresh of a new layout leaves ghosts of the old one.
    renderer.promoteNextRefresh(HalDisplay::HALF_REFRESH);
  }
  requestUpdate(true);
}

bool HomeActivity::handleOrientationShortcut() {
  using Button = MappedInputManager::Button;
  const bool rightDown = mappedInput.isPressed(Button::Right) && mappedInput.isPressed(Button::Down);
  const bool leftUp = mappedInput.isPressed(Button::Left) && mappedInput.isPressed(Button::Up);
  const bool anyHeld = mappedInput.isPressed(Button::Right) || mappedInput.isPressed(Button::Down) ||
                       mappedInput.isPressed(Button::Left) || mappedInput.isPressed(Button::Up);
  if (rightDown || leftUp) {
    if (!shortcutHeld) {
      shortcutHeld = true;
      // Undo the selection move of the first button of the pair.
      selectorIndex = shortcutAnchorIndex;
      changeOrientation(rightDown ? ScreenOrientation::next(SETTINGS.orientation)
                                  : ScreenOrientation::previous(SETTINGS.orientation));
    }
    return true;
  }
  if (shortcutHeld) {
    if (anyHeld) return true;
    shortcutHeld = false;
    return true;
  }
  if (!anyHeld) shortcutAnchorIndex = selectorIndex;
  return false;
}

bool HomeActivity::coversHidden() const {
  const auto orientation = renderer.getOrientation();
  return !coverGridUi && (orientation == GfxRenderer::Orientation::LandscapeClockwise ||
                          orientation == GfxRenderer::Orientation::LandscapeCounterClockwise);
}

int HomeActivity::firstSelectableIndex() const {
  if (!coversHidden() || UITheme::getInstance().getMetrics().homeContinueReadingInMenu) return 0;
  return static_cast<int>(recentBooks.size());
}
