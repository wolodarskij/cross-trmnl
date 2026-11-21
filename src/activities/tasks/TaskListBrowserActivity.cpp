#include "TaskListBrowserActivity.h"

#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <array>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "MappedInputManager.h"
#include "activities/editor/TextEditorActivity.h"
#include "activities/tasks/TasksActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "components/icons/editor.h"
#include "fontIds.h"
#include "tasks/TaskFile.h"
#include "tasks/TaskRenderer.h"

namespace fui = freeink::ui;

namespace {
// Long enough for a real list name, short enough to stay one header line.
constexpr size_t kMaxListNameChars = 48;
// Same hold as the list view's and the editor's long-Confirm.
constexpr unsigned long kOptionsHoldMs = 700;

enum class ListAction : uint8_t { Open, Edit, SleepScreen, ToggleDone, Export };
constexpr size_t kMaxListActions = 5;
}  // namespace

void TaskListBrowserActivity::loadLists() {
  rowItems_.clear();
  tasks::scanLists(lists_);

  // Through the same rule the sleep screen uses, so the marked row is the list
  // it will actually draw — including the first-list fallback.
  const std::string sleepId = tasks::sleepListId(lists_);
  sleepRow_ = -1;

  rowItems_.reserve(lists_.size() + 1);
  for (size_t i = 0; i < lists_.size(); i++) {
    fui::ListItem item;
    item.label = lists_[i].c_str();
    item.icon = listIconFor(UIIcon::Text);
    item.actionValue = static_cast<int16_t>(i);
    if (lists_[i] == sleepId) {
      sleepRow_ = static_cast<int>(i);
      item.value = tr(STR_TASK_SLEEP_MARK);
    }
    rowItems_.push_back(item);
  }

  // Always last, so row i stays lists_[i] for every list row.
  fui::ListItem newRow;
  newRow.label = tr(STR_TASK_NEW_LIST);
  newRow.icon = fui::bitmapFromIcon(icon_file_plus_24);
  newRow.actionValue = static_cast<int16_t>(lists_.size());
  rowItems_.push_back(newRow);
}

void TaskListBrowserActivity::reloadAndSelect(const std::string& listId) {
  loadLists();
  for (size_t i = 0; i < lists_.size(); i++) {
    if (lists_[i] == listId) {
      moveSelectionTo(static_cast<int>(i));
      return;
    }
  }
  const int last = static_cast<int>(rowItems_.size()) - 1;
  if (nav.selected > last) moveSelectionTo(last);
}

void TaskListBrowserActivity::onEnter() {
  UiListActivity::onEnter();
  // Reopening the browser lands on the list that was last used.
  reloadAndSelect(APP_STATE.taskListId);
  requestUpdate();
}

const char* TaskListBrowserActivity::headerTitle() const { return tr(STR_TASKS); }

void TaskListBrowserActivity::onBackButton() { onGoHome(); }

void TaskListBrowserActivity::activateIndex(const int index) {
  if (index < 0 || index >= static_cast<int>(rowItems_.size())) return;
  if (optionPopup.isActive()) return;
  app.clearTapFlash();  // we are leaving this screen; a lingering flash would gray a row on return

  if (index == static_cast<int>(lists_.size())) {
    createList();
    return;
  }
  openList(lists_[index]);
}

void TaskListBrowserActivity::onRowLongPress(const int index) { openOptions(index); }

void TaskListBrowserActivity::openList(const std::string& listId) {
  auto view = makeUniqueNoThrow<TasksActivity>(renderer, mappedInput, listId);
  if (!view) {
    LOG_ERR("TSK", "OOM: task view for %s", listId.c_str());
    return;
  }
  APP_STATE.taskListId = listId;
  APP_STATE.saveToFile();
  // The view does not create or delete lists, but its editor can be used to
  // save the file under another name, so rescan on return.
  startActivityForResult(std::move(view), [this, listId](const ActivityResult&) {
    reloadAndSelect(listId);
    requestUpdate();
  });
}

void TaskListBrowserActivity::openOptions(const int index) {
  // "+ New list" has nothing to configure; holding it just does what it says.
  if (index == static_cast<int>(lists_.size())) {
    app.clearTapFlash();
    createList();
    return;
  }
  if (index < 0 || index >= static_cast<int>(lists_.size())) return;
  app.clearTapFlash();
  moveSelectionTo(index);

  std::array<ListAction, kMaxListActions> actions{};
  std::array<const char*, kMaxListActions> labels{};
  size_t count = 0;
  const auto add = [&](const ListAction action, const char* label) {
    actions[count] = action;
    labels[count] = label;
    count++;
  };
  add(ListAction::Open, tr(STR_OPEN));
  add(ListAction::Edit, tr(STR_TASK_EDIT_TEXT));
  // Already the sleep list: nothing to choose, and the row says so.
  if (index != sleepRow_) add(ListAction::SleepScreen, tr(STR_TASK_SLEEP_SHOW));
  add(ListAction::ToggleDone, SETTINGS.taskHideDone ? tr(STR_TASK_SHOW_DONE) : tr(STR_TASK_HIDE_DONE));
  add(ListAction::Export, tr(STR_TASK_EXPORT));

  const std::string listId = lists_[index];
  optionPopup.show(tr(STR_TASK_OPTIONS), listId.c_str(), labels.data(), static_cast<int>(count), 0,
                   [this, actions, count, listId](const int selected) {
                     if (selected < 0 || static_cast<size_t>(selected) >= count) return;
                     switch (actions[selected]) {
                       case ListAction::Open:
                         openList(listId);
                         break;
                       case ListAction::Edit:
                         openEditor(listId);
                         break;
                       case ListAction::SleepScreen:
                         showOnSleepScreen(listId);
                         break;
                       case ListAction::ToggleDone:
                         // Persisted immediately, like every other setting.
                         SETTINGS.taskHideDone = SETTINGS.taskHideDone ? 0 : 1;
                         SETTINGS.saveToFile();
                         requestUpdate();
                         break;
                       case ListAction::Export:
                         exportPages(listId);
                         break;
                     }
                   });
  requestUpdate();
}

void TaskListBrowserActivity::openEditor(const std::string& listId) {
  auto editor = makeUniqueNoThrow<TextEditorActivity>(renderer, mappedInput, tasks::listPath(listId), 0,
                                                      /*saveOnBack=*/true);
  if (!editor) {
    LOG_ERR("TSK", "OOM: editor for %s", listId.c_str());
    return;
  }
  startActivityForResult(std::move(editor), [this, listId](const ActivityResult&) {
    reloadAndSelect(listId);
    requestUpdate();
  });
}

void TaskListBrowserActivity::showOnSleepScreen(const std::string& listId) {
  APP_STATE.taskSleepListId = listId;
  APP_STATE.saveToFile();
  reloadAndSelect(listId);  // moves the "Sleep screen" marker

  if (SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::TASKS) {
    showMessage(tr(STR_TASK_SLEEP_SET));
    return;
  }
  // The list is chosen, but the sleep screen draws something else entirely:
  // offer the switch here rather than leave it to be found in Settings.
  auto confirm = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, tr(STR_TASK_SLEEP_USE), listId);
  if (!confirm) {
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(confirm), [this](const ActivityResult& result) {
    if (!result.isCancelled) {
      SETTINGS.sleepScreen = CrossPointSettings::SLEEP_SCREEN_MODE::TASKS;
      SETTINGS.saveToFile();
    }
    requestUpdate();
  });
}

void TaskListBrowserActivity::exportPages(const std::string& listId) {
  // Loaded only for the render; the list is freed again on return.
  TaskFile file;
  const bool ok = file.load(tasks::listPath(listId)) &&
                  taskrender::refreshPages(renderer, file, listId, SETTINGS.taskHideDone != 0);
  showMessage(ok ? tr(STR_TASK_EXPORTED) : tr(STR_TASK_EXPORT_FAILED));
}

void TaskListBrowserActivity::showMessage(const char* text) {
  GUI.drawPopup(renderer, text);
  renderer.displayBuffer();
  delay(900);
  requestUpdate();
}

void TaskListBrowserActivity::createList() {
  auto keyboard =
      makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_TASK_LIST_NAME), "", kMaxListNameChars);
  if (!keyboard) {
    LOG_ERR("TSK", "OOM: keyboard for new list");
    return;
  }
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    if (result.isCancelled) {
      requestUpdate();
      return;
    }
    // Same FAT32 clean-up as the editor's "+ New text file". A typed ".md" is
    // dropped because the id is the stem and listPath() adds the extension.
    char sanitized[128];
    FsHelpers::sanitizePathComponentForFat32(std::get<KeyboardResult>(result.data).text.c_str(), sanitized,
                                             sizeof(sanitized));
    std::string listId{sanitized};
    if (FsHelpers::hasMarkdownExtension(listId)) listId.resize(listId.size() - 3);
    if (listId.empty()) {
      requestUpdate();
      return;
    }

    if (!tasks::createList(listId)) {
      showMessage(tr(STR_EDITOR_SAVE_FAILED));
      reloadAndSelect(listId);
      requestUpdate();
      return;
    }

    // Caret on the empty task under the heading, ready for its text.
    auto editor = makeUniqueNoThrow<TextEditorActivity>(renderer, mappedInput, tasks::listPath(listId), 1,
                                                        /*saveOnBack=*/true);
    if (!editor) {
      LOG_ERR("TSK", "OOM: editor for new list %s", listId.c_str());
      reloadAndSelect(listId);
      requestUpdate();
      return;
    }
    startActivityForResult(std::move(editor), [this, listId](const ActivityResult&) {
      reloadAndSelect(listId);
      requestUpdate();
    });
  });
}

bool TaskListBrowserActivity::handleCustomInput() {
  return optionPopup.handleInput(mappedInput, [this] { requestUpdate(); });
}

bool TaskListBrowserActivity::handleButtons() {
  // Hold Confirm for the list's options, the button twin of the touch
  // long-press. wasLongPressed() suppresses the release that follows.
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Confirm, kOptionsHoldMs)) {
    openOptions(nav.selected);
    return true;
  }
  return UiListActivity::handleButtons();
}

void TaskListBrowserActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  screen.setContentMargin(fui::Insets{static_cast<int16_t>(safe.y + metrics.topPadding + metrics.headerHeight),
                                      static_cast<int16_t>(renderer.getScreenWidth() - (safe.x + safe.width)),
                                      static_cast<int16_t>(renderer.getScreenHeight() - (safe.y + safe.height)),
                                      static_cast<int16_t>(safe.x)});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  // The options — the sleep-screen choice among them — sit behind a hold,
  // which nothing on screen would otherwise mention.
  const int helpLineHeight = renderer.getLineHeight(SMALL_FONT_ID);
  const fui::Rect band = screen.takeBottom(static_cast<int16_t>(helpLineHeight + metrics.verticalSpacing));
  GUI.drawHelpText(renderer, Rect{band.x, band.y + metrics.verticalSpacing, band.width, helpLineHeight},
                   tr(STR_TASK_HOLD_OPTIONS));

  fui::ListProps props;
  props.items = rowItems_.data();
  props.count = static_cast<uint16_t>(rowItems_.size());
  props.action = ACTION_ROW;
  props.inputMask = static_cast<uint16_t>(fui::InputTouch | fui::InputLongPress);  // buttons stay in loop()
  syncListViewport(screen, props);
  screen.list(props);
}

void TaskListBrowserActivity::render(RenderLock&& lock) {
  if (optionPopup.processRender(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}
