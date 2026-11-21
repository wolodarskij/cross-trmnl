#pragma once

#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"

// Lists the *.md checklists in /tasks and opens the selected one in a
// TasksActivity. A final "+ New list" row names a list on the keyboard, writes
// it, and opens it in TextEditorActivity. Back returns to the home menu.
//
// Holding Confirm on a list (or a touch long-press) opens that list's options:
// open it, edit it in the Text editor, show it on the sleep screen, hide or
// show completed tasks, export its pages. The sleep-screen list is chosen here
// and only here, and its row says "Sleep screen", so which list the Tasks
// sleep screen draws is never a side effect of which list was opened last.
//
// Rendered pages (<name>-<page>.bmp) live in the same folder; the scan filters
// on .md so they never appear as lists.
class TaskListBrowserActivity final : public UiListActivity {
 public:
  explicit TaskListBrowserActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("TaskListBrowser", renderer, mappedInput, /*wantsTouchLongPress=*/true) {}

  void onEnter() override;
  void render(RenderLock&&) override;

 private:
  int listCount() const override { return static_cast<int>(rowItems_.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
  bool handleCustomInput() override;
  bool handleButtons() override;
  const char* headerTitle() const override;
  void onBackButton() override;

  void loadLists();
  // Re-scans /tasks and puts the selection on `listId` when it is listed.
  void reloadAndSelect(const std::string& listId);
  // Keyboard for the name -> createList() -> TextEditorActivity.
  void createList();

  void openList(const std::string& listId);
  void openOptions(int index);
  void openEditor(const std::string& listId);
  // Makes `listId` the sleep-screen list, then offers to switch the sleep
  // screen mode to Tasks when it is set to something else.
  void showOnSleepScreen(const std::string& listId);
  void exportPages(const std::string& listId);
  void showMessage(const char* text);

  // Stem (no extension) of each list, which is also its id for page paths.
  // Row i is lists_[i]; the "+ New list" row comes after them.
  std::vector<std::string> lists_;
  std::vector<freeink::ui::ListItem> rowItems_;
  // Row index of the list the sleep screen shows, -1 when there are no lists.
  int sleepRow_ = -1;

  OptionPopup optionPopup;
};
