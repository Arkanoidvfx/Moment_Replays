// The settings window (Tools > Moment Replays), variant B: six pages on the left, every change applies at once and
// "All changes saved" confirms it. Colours come from OBS's palette, so the window follows the OBS theme.
// Pages live in page_*.cpp; the building blocks in kit.h and parts.h. Design: docs/WINDOW_B.md.
#pragma once
#include "core/settings.h"

#include <QDialog>

namespace mr {

class Plugin;
class NavList;
class PageStack;
class SavedPill;
class KeyField;

class SettingsWindow : public QDialog {
	Q_OBJECT
public:
	SettingsWindow(Plugin *plugin, QWidget *parent);
	void save_shots(const QString &folder); // tests: every page as a PNG
	std::string self_test();                // tests: operates the controls; returns what it did
	QStringList misfits();                  // tests: texts cut off and pages wider than the window, this language
	void show_page(int index);

	enum Page { Overview, Saving, Naming, AutoScene, Sounds, General, PageCount };

private:
	void build();   // all pages, in the current language
	void refresh(); // everything that shows live state
	void commit(const std::function<void(Settings &)> &change, bool explicitly_pick_capture = false);
	void saved();   // the pill under the pages
	bool on_page(Page page) const;
	QWidget *page_overview();
	QWidget *page_saving();
	QWidget *page_naming();
	QWidget *page_autoscene();
	QWidget *page_sounds();
	QWidget *page_general();
	QWidget *sidebar();
	KeyField *key_field(const std::string &hotkey); // one of the plugin's own five keys

	Plugin *plugin;
	NavList *nav = nullptr;
	PageStack *pages = nullptr;
	SavedPill *pill = nullptr;
	int current_page = 0;
	bool building = false, rebuild_queued = false;
	std::vector<std::function<void()>> refreshers;
	std::function<bool(const std::string &code)> pick_language; // tests
	struct MotionDemo {
		Page page;
		const char *name;
		int at_ms; // when the frame is taken
		std::function<void()> start; // plays the page's animations on screen-only state
	};
	std::vector<MotionDemo> motion_demos; // tests: frames in the middle of the board's animations
};

} // namespace mr
