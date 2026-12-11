// General: updates, what happens when OBS starts and closes, and the settings file.
#include "window.h"
#include "kit.h"
#include "parts.h"
#include "texts.h"
#include "obs/plugin.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QHBoxLayout>
#include <QUrl>
#include <QVBoxLayout>

namespace mr {

QWidget *SettingsWindow::page_general()
{
	Look look = look_of(this);
	QVBoxLayout *body;
	QWidget *page = page_of(T("General"), body);
	const Settings &s = plugin->settings();

	auto *card = new Card();
	Row status = make_row({}, {}, G_SYNC);
	auto *check = new Button(T("Check now"));
	auto *release = new Button({}, G_EXTERNAL, Button::Icon);
	release->setToolTip(T("Open the release page"));
	release->setAccessibleName(T("Open the release page"));
	status.controls->addWidget(check);
	status.controls->addWidget(release);
	card->add(status.widget);
	body->addWidget(card);
	connect(check, &QAbstractButton::clicked, this, [this, check] {
		check->set_spinning(true); // at once; the refresh below takes over
		plugin->check_updates(true);
	});
	connect(release, &QAbstractButton::clicked, this, [this] {
		if (test_mode())
			return;
		const UpdateResult *result = plugin->update_result();
		QDesktopServices::openUrl(QUrl(qs(result && !result->release_url.empty()
							  ? result->release_url
							  : std::string("https://github.com/") + UPDATE_REPO + "/releases/latest")));
	});

	auto switch_row = [&](Card *into, const QString &title, const QString &sub, ushort icon, bool Settings::*field) {
		Row row = make_row(title, sub, icon);
		auto *toggle = new ToggleSwitch();
		toggle->set_checked_quietly(s.*field);
		toggle->setAccessibleName(title);
		row.controls->addWidget(toggle);
		connect(toggle, &ToggleSwitch::toggled, this, [this, field](bool on) { commit([&](Settings &next) { next.*field = on; }); });
		into->add(row.widget);
		return row;
	};
	body->addWidget(page_heading(T("When OBS starts")));
	auto *start_card = new Card();
	switch_row(start_card, T("Start the replay buffer"), T("Without it, clips can't be saved until you press Start Replay Buffer"),
		   G_RADIO, &Settings::replay_buffer_autostart);
	switch_row(start_card, T("Skip the Safe Mode question after a crash"), T("OBS still asks when it crashed while starting"),
		   G_WARNING, &Settings::skip_crash_prompt);
	body->addWidget(start_card);

	body->addWidget(page_heading(T("When OBS closes")));
	auto *close_card = new Card();
	switch_row(close_card, T("Close OBS without asking"),
		   T("While only the replay buffer runs. OBS still asks during a stream or recording."), G_POWER,
		   &Settings::close_without_asking);
	body->addWidget(close_card);

	body->addWidget(page_heading(T("Settings")));
	auto *file_card = new Card();
	QString settings_file = QDir::toNativeSeparators(qs(path_u8(plugin->settings_path())));
	Row file = make_row(T("Settings file"), {}, G_PAGE);
	QStringList parts = settings_file.split('\\');
	file.set_sub(parts.size() > 2 ? QString(QChar(0x2026)) + "\\" + parts.mid(parts.size() - 2).join('\\') : settings_file);
	file.sub->setStyleSheet(QString("font-family:'Cascadia Mono',Consolas;font-size:12px;color:%1").arg(look.muted.name()));
	file.sub->setToolTip(settings_file);
	auto *reveal = new Button(T("Show in folder"), G_OPEN_FOLDER);
	file.controls->addWidget(reveal);
	connect(reveal, &QAbstractButton::clicked, this, [this] { show_in_folder(qs(path_u8(plugin->settings_path()))); });
	file_card->add(file.widget);
	if (!plugin->imported_from().empty())
		file_card->add(make_row(T("Taken over from the script"),
					T("Folders, naming rules, sounds and hotkeys were read from %1. That file was not changed.")
						.arg(native(plugin->imported_from())),
					G_IMPORT)
				       .widget);
	body->addWidget(file_card);
	body->addStretch(1);

	refreshers.push_back([=, this]() mutable {
		if (!on_page(General))
			return;
		const UpdateResult *result = plugin->update_result();
		bool busy = plugin->update_running();
		check->setEnabled(!busy);
		check->set_spinning(busy);
		check->setText(busy ? T("Checking...") : T("Check now"));
		check->updateGeometry();
		ushort icon = G_SYNC;
		QColor color = look.text2;
		QString title = T("Moment Replays %1").arg(VERSION), sub;
		const QLocale locale(qs(plugin->settings().interface_language));
		QString when = result ? ago(result->checked_at, locale) : QString();
		if (busy) {
			sub = T("Checking for updates...");
		} else if (!result) {
			sub = T("Not checked yet. Updates install at the next OBS start.");
		} else {
			QString latest = qs(result->latest);
			switch (result->state) {
			case UpdateResult::Current:
				icon = G_OK, color = look.ok;
				sub = T("Up to date, checked %1. Updates install at the next OBS start.").arg(when);
				break;
			case UpdateResult::Installed:
				icon = G_DOWNLOAD, color = look.ok;
				title = T("Version %1 is installed").arg(latest);
				sub = T("Restart OBS to use it. Running now: %1.").arg(VERSION);
				break;
			case UpdateResult::Available: {
				icon = G_WARNING, color = look.warn;
				title = T("Version %1 is available but was not installed").arg(latest);
				const std::string &why = result->reason;
				sub = why == "update_reason_dev"       ? T("This is a development build.")
				      : why == "update_reason_tag"     ? T("The release has an unexpected version tag.")
				      : why == "update_reason_damaged" ? T("%1 was damaged on the way.").arg(qs(result->detail))
				      : why == "update_reason_folder"  ? T("The plugin folder can't be written.")
								       : T("That release has no files for the plugin.");
				break;
			}
			case UpdateResult::NoRelease:
				sub = T("No release is published yet.");
				break;
			default:
				icon = G_ERROR, color = look.bad;
				title = T("Update check failed");
				sub = T("See the OBS log for details. OBS will check again the next time it starts.");
			}
		}
		set_glyph(status.icon, icon, color);
		status.title->setText(title);
		status.set_sub(sub);
	});
	return page;
}

} // namespace mr
