// Saving: every action with its key and where it saves. OBS's own keys (Save replay, OBS recording) are edited here
// too and written to OBS. The clips folder is OBS's recording folder.
#include "window.h"
#include "kit.h"
#include "parts.h"
#include "texts.h"
#include "obs/plugin.h"
#include "core/naming.h"

#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QSlider>
#include <QPainter>
#include <QSpinBox>
#include <QTimer>
#include <QStorageInfo>
#include <QStyle>
#include <QVBoxLayout>

#include <util/dstr.h>

namespace mr {

namespace {
// A picture as wide as its room allows, up to `widest` px, keeping its shape: it never pushes the page sideways.
class WidePicture : public QWidget {
public:
	WidePicture(QPixmap p, int widest_) : picture(std::move(p)), widest(widest_)
	{
		QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Fixed);
		policy.setHeightForWidth(true);
		setSizePolicy(policy);
	}
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override { return std::min(width, widest) * picture.height() / std::max(1, picture.width()); }
	QSize sizeHint() const override { return {widest, heightForWidth(widest)}; }
	QSize minimumSizeHint() const override { return {160, heightForWidth(160)}; }

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		painter.setRenderHint(QPainter::SmoothPixmapTransform);
		int width = std::min(this->width(), widest);
		painter.drawPixmap(QRect(0, 0, width, heightForWidth(width)), picture);
	}

private:
	QPixmap picture;
	int widest;
};
} // namespace
namespace {

const char *SAVE_REPLAY[] = {"OBSBasic.SaveReplayBuffer", "ReplayBuffer.Save"};
const char *OBS_RECORD[] = {"OBSBasic.StartRecording", "OBSBasic.StopRecording"};

// "Ctrl + F10 is used by Mute Mic. Move it here?" under a key field.
void ask_to_move(QWidget *field, const QString &combo, const QString &holder, std::function<void()> move)
{
	auto *popup = new Popup(field);
	popup->box->setContentsMargins(14, 12, 12, 12);
	popup->box->setSpacing(4);
	auto *title = new QLabel(T("%1 is used by %2").arg(combo, holder));
	title->setObjectName("mrRowTitle");
	auto *sub = new QLabel(T("Move it here? %1 will be left with no key.").arg(holder));
	sub->setObjectName("mrSub");
	sub->setWordWrap(true);
	sub->setFixedWidth(280);
	popup->box->addWidget(title);
	popup->box->addWidget(sub);
	auto *buttons = new QHBoxLayout();
	buttons->setContentsMargins(0, 8, 0, 0);
	buttons->addStretch(1);
	auto *cancel = new Button(T("Cancel"));
	auto *here = new Button(T("Move here (Enter)"), 0, Button::Primary);
	buttons->addWidget(cancel);
	buttons->addWidget(here);
	popup->box->addLayout(buttons);
	QObject::connect(cancel, &QAbstractButton::clicked, popup, [popup] { popup->close_animated(); });
	QObject::connect(here, &QAbstractButton::clicked, popup, [popup, move] {
		move();
		popup->close_animated();
	});
	here->setFocus();
	popup->open();
	here->setFocus();
}

QString combo_text(const json &binding)
{
	QStringList parts;
	for (auto [flag, label] : {std::pair{"control", "Ctrl"}, {"alt", "Alt"}, {"shift", "Shift"}, {"command", "Win"}})
		if (binding.value(flag, false))
			parts << label;
	dstr key = {};
	obs_key_to_str(obs_key_from_name(binding.value("key", "").c_str()), &key);
	parts << QString::fromUtf8(key.array ? key.array : "");
	dstr_free(&key);
	return parts.join(" + ");
}

} // namespace

QWidget *SettingsWindow::page_saving()
{
	Look look = look_of(this);
	QVBoxLayout *body;
	QWidget *page = page_of(T("Saving"), body);
	const Settings &s = plugin->settings();
	std::vector<std::function<void()>> live; // run by this page's refresher

	// A key field with its remove button. `names` are the hotkey names this field owns (not "taken" by itself).
	auto keys = [&](Row &row, KeyField *field, std::vector<std::string> names, std::function<void()> clear) {
		auto *remove = new Button({}, G_CLOSE, Button::Icon);
		remove->setToolTip(T("Remove the key"));
		remove->setAccessibleName(T("Remove the key"));
		auto own = std::make_shared<std::vector<std::string>>(std::move(names));
		auto except = [own] {
			std::vector<const char *> list;
			for (auto &name : *own)
				list.push_back(name.c_str());
			return list;
		};
		field->taken_by = [this, except](const json &binding) {
			auto list = except();
			switch (list.size()) { // initializer lists are built here, at the call
			case 1:
				return qs(plugin->hotkey_holder(binding, {list[0]}));
			default:
				return qs(plugin->hotkey_holder(binding, {list[0], list[1]}));
			}
		};
		field->on_taken = [this, field, except](const json &binding, const QString &holder) {
			ask_to_move(field, combo_text(binding), holder, [this, field, except, binding] {
				auto list = except();
				if (list.size() == 1)
					plugin->take_hotkey(binding, {list[0]});
				else
					plugin->take_hotkey(binding, {list[0], list[1]});
				field->store(json::array({binding}));
			});
		};
		row.controls->addWidget(field);
		row.controls->addWidget(remove);
		connect(remove, &QAbstractButton::clicked, this, [this, clear] {
			clear();
			saved();
			refresh();
		});
		live.push_back([field, remove] {
			field->show_binding();
			remove->setVisible(field->accessibleName() != T("No key"));
		});
		auto policy = remove->sizePolicy();
		policy.setRetainSizeWhenHidden(true);
		remove->setSizePolicy(policy);
	};
	auto plugin_keys = [&](Row &row, const std::string &name) {
		KeyField *field = key_field(name);
		keys(row, field, {name}, [this, name] { plugin->set_hotkey_bindings(name, json::array()); });
		return field;
	};
	auto obs_keys = [&](Row &row, const char *const (&names)[2]) {
		std::string a = names[0], b = names[1];
		auto *field = new KeyField([this, a, b] { return plugin->obs_key_text({a.c_str(), b.c_str()}); },
					   [this, a, b](const json &bindings) {
						   plugin->set_obs_hotkey({a.c_str(), b.c_str()}, bindings);
						   saved();
					   });
		keys(row, field, {a, b}, [this, a, b] { plugin->set_obs_hotkey({a.c_str(), b.c_str()}, json::array()); });
		return field;
	};
	auto browse_for = [this](std::string Settings::*path) {
		auto *browse = new Button(T("Browse"));
		connect(browse, &QAbstractButton::clicked, this, [this, path] {
			const Settings &now = plugin->settings();
			QString chosen = QFileDialog::getExistingDirectory(this, {}, native((now.*path).empty() ? path_u8(plugin->base_path()) : now.*path));
			if (chosen.isEmpty())
				return;
			std::string value = QDir::toNativeSeparators(chosen).toStdString();
			commit([&](Settings &next) { next.*path = value; });
			refresh();
		});
		return browse;
	};
	auto mono_sub = [&](Row &row) { // a path: one line, shortened in the middle, never widening the page
		row.sub->setTextFormat(Qt::RichText);
		row.sub->setWordWrap(false);
		row.sub->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	};

	// ---- clips
	body->addWidget(page_heading(T("Clips")));
	auto *clips = new Card();

	Row save = make_row(T("Save replay"), {}, G_SAVE);
	add_tag(save, "OBS");
	auto *length_line = new QHBoxLayout();
	length_line->setSpacing(8);
	length_line->setContentsMargins(0, 4, 0, 0);
	auto *keeps = new QLabel(T("Keeps the last"));
	keeps->setObjectName("mrSub");
	auto *length = new RollingSpin<QSpinBox>();
	length->setRange(5, 21600);
	length->setValue(plugin->replay_buffer_seconds());
	length->setFixedSize(82, 28);
	length->setAlignment(Qt::AlignRight);
	length->setAccessibleName(T("Replay length, seconds"));
	length->setKeyboardTracking(false);
	auto *unit = new QLabel(T("s"));
	unit->setObjectName("mrSub");
	length_line->addWidget(keeps);
	length_line->addWidget(length);
	length_line->addWidget(unit);
	length_line->addStretch(1);
	save.texts->addLayout(length_line);
	obs_keys(save, SAVE_REPLAY);
	auto restarted_at = std::make_shared<qint64>(0);
	connect(length, &QSpinBox::valueChanged, this, [this, restarted_at](int value) {
		plugin->set_replay_buffer_seconds(value);
		if (obs_frontend_replay_buffer_active())
			*restarted_at = QDateTime::currentMSecsSinceEpoch();
		saved();
		refresh();
	});
	live.push_back([this, length, save, restarted_at] {
		bool recent = QDateTime::currentMSecsSinceEpoch() - *restarted_at < 8000;
		save.set_note(recent ? T("The replay buffer restarts with the new length, so it starts empty.") : QString(),
			      look_of(length).muted);
		if (!length->hasFocus()) {
			QSignalBlocker block(length);
			length->setValue(plugin->replay_buffer_seconds());
		}
	});
	clips->add(save.widget);
	// Tests: the number roll, on the shown text only (the value and OBS's setting stay as they are).
	motion_demos.push_back({Saving, "spin", 80, [length] {
		QLineEdit *edit = length->findChild<QLineEdit *>();
		auto show_text = [edit](int value) {
			QSignalBlocker quiet(edit);
			edit->setText(QString::number(value));
		};
		roll(edit, 1, [show_text, length] { show_text(length->value() + 1); });
		QTimer::singleShot(400, length, [show_text, length] { show_text(length->value()); });
	}});

	Row brief = make_row(T("Save short clip"), {}, G_CUT);
	auto *percent_line = new QHBoxLayout();
	percent_line->setSpacing(10);
	percent_line->setContentsMargins(0, 6, 0, 0);
	auto *percent = new QSlider(Qt::Horizontal);
	percent->setRange(1, 20); // 5 % steps
	percent->setValue(s.short_buffer_percent / 5);
	percent->setFixedWidth(200);
	percent->setAccessibleName(T("Short clip length"));
	auto *percent_label = new QLabel();
	percent_line->addWidget(percent);
	percent_line->addWidget(percent_label);
	percent_line->addStretch(1);
	brief.texts->addLayout(percent_line);
	plugin_keys(brief, "save_buffer_half");
	connect(percent, &QSlider::valueChanged, this, [this](int value) {
		commit([&](Settings &next) { next.short_buffer_percent = value * 5; });
		refresh();
	});
	live.push_back([this, brief, percent, percent_label] {
		const Settings &now = plugin->settings();
		int seconds = plugin->replay_buffer_seconds();
		brief.set_sub(T("The last %1 % of the replay (%2 s)").arg(now.short_buffer_percent).arg(seconds * now.short_buffer_percent / 100));
		percent_label->setText(QString("%1 %").arg(now.short_buffer_percent));
		QSignalBlocker block(percent);
		percent->setValue(now.short_buffer_percent / 5);
		if (!plugin->ffmpeg_found() && !plugin->hotkey_text("save_buffer_half").empty())
			brief.set_note(T("Short clips need ffmpeg, which was not found. Until then this key saves the full clip."),
				       look_of(percent).warn);
		else
			brief.set_note({}, {});
	});
	clips->add(brief.widget);

	Row alternative = make_row(T("Save to the alternative folder"), {}, G_FOLDER_MOVE);
	mono_sub(alternative);
	alternative.controls->addWidget(browse_for(&Settings::clips_override_path));
	plugin_keys(alternative, "save_buffer_override_folder");
	clips->add(alternative.widget);

	Row open = make_row(T("Open last saved video"), T("Waits for a save that is still being written"), G_PLAY);
	plugin_keys(open, "open_last_video");
	clips->add(open.widget);

	Row mark = make_row(T("Mark moment"), T("The next clip that contains this moment shows it in Moment Player"), G_FLAG);
	add_tag(mark, T("Moment Player only"), true); // marks are read from the clip's info, which other players ignore
	mark.sub->setTextFormat(Qt::RichText);
	mark.sub->setText(with_player_logo(T("The next clip that contains this moment shows it in Moment Player")));
	plugin_keys(mark, "mark_moment");
	clips->add(mark.widget);
	QPixmap timeline(":/moment-replays/Moment_Timeline_Marks.png");
	if (!timeline.isNull()) {
		auto *picture_box = new QWidget();
		auto *picture_column = new QVBoxLayout(picture_box);
		picture_column->setContentsMargins(42, 0, 16, 14);
		picture_column->setSpacing(8);
		auto *picture = new WidePicture(timeline, 625);
		picture->setAccessibleName(T("Moment Player timeline with four marks"));
		picture_column->addWidget(picture);
		QLabel *hint = hint_label(with_player_logo(T("Four marks, as Moment Player shows them. The clip opens 3 s before the "
							      "first; PgUp and PgDn jump between marks.")));
		hint->setTextFormat(Qt::RichText);
		picture_column->addWidget(hint);
		clips->box->addWidget(picture_box); // part of the Mark moment row: no line between them
	}
	body->addWidget(clips);

	// ---- recording
	body->addSpacing(10);
	body->addWidget(page_heading(T("Recording")));
	auto *recording = new Card();
	Row obs_record = make_row(T("OBS recording"), {}, G_RADIO);
	add_tag(obs_record, "OBS");
	mono_sub(obs_record);
	obs_keys(obs_record, OBS_RECORD);
	recording->add(obs_record.widget);
	Row separate = make_row(T("Separate recording"), {}, G_VIDEO);
	mono_sub(separate);
	separate.controls->addWidget(browse_for(&Settings::recording_alt_folder));
	plugin_keys(separate, "record_alternative_folder");
	recording->add(separate.widget);
	body->addWidget(recording);

	// ---- folders
	body->addSpacing(10);
	body->addWidget(page_heading(T("Folders")));
	auto *folders = new Card();
	Row base = make_row(T("Clips folder"), {}, G_FOLDER);
	mono_sub(base);
	auto *by = new Segmented({T("By game"), T("By game + links in %1").arg(QDir(qs(s.clips_links_folder_path)).dirName())});
	by->set_current(s.clips_create_links ? 1 : 0, false);
	auto *by_line = new QHBoxLayout();
	by_line->setContentsMargins(0, 8, 0, 0);
	by_line->addWidget(by);
	by_line->addStretch(1);
	base.texts->addLayout(by_line);
	auto *links_info = new QLabel();
	links_info->setObjectName("mrSub");
	links_info->setWordWrap(true);
	links_info->setTextFormat(Qt::RichText);
	links_info->setContentsMargins(0, 6, 0, 0);
	base.texts->addWidget(links_info);
	auto *use_for_obs = new Button(T("Use for OBS too"), 0, Button::Link); // under the note that says OBS saves elsewhere
	use_for_obs->hide();
	base.texts->insertWidget(base.texts->indexOf(base.note) + 1, use_for_obs, 0, Qt::AlignLeft);
	auto *base_browse = new Button(T("Browse"));
	base.controls->addWidget(base_browse);
	connect(use_for_obs, &QAbstractButton::clicked, this, [this] {
		// An older setup: clips in their own folder, OBS saving elsewhere. One folder for both from now on.
		plugin->set_obs_recording_path(plugin->settings().clips_base_path);
		commit([](Settings &next) { next.clips_base_path.clear(); });
		saved();
		refresh();
	});
	base.line->setAlignment(base.controls, Qt::AlignTop);
	connect(base_browse, &QAbstractButton::clicked, this, [this] {
		QString chosen = QFileDialog::getExistingDirectory(this, {}, native(path_u8(plugin->base_path())));
		if (chosen.isEmpty())
			return;
		std::string value = QDir::toNativeSeparators(chosen).toStdString();
		plugin->set_obs_recording_path(value); // OBS saves here too: the clips folder is OBS's recording folder
		commit([](Settings &next) { next.clips_base_path.clear(); });
		saved();
		refresh();
	});
	connect(by, &Segmented::picked, this, [this](int index) {
		commit([&](Settings &next) { next.clips_create_links = index == 1; });
		refresh();
	});
	folders->add(base.widget);

	Row other = make_row(T("Folder for selected apps"), T("Their clips go into one folder, not one each"), G_FOLDER);
	auto *chips = new QLabel();
	chips->setTextFormat(Qt::RichText);
	chips->setContentsMargins(0, 6, 0, 0);
	other.texts->addWidget(chips);
	auto *edit_apps = new Button(T("Edit"));
	other.controls->addWidget(edit_apps);
	folders->add(other.widget);
	body->addWidget(folders);
	body->addWidget(hint_label(T("The same keys also show in OBS Settings, Hotkeys under [Moment Replays]. A change in either place is kept.")));
	body->addStretch(1);

	connect(edit_apps, &QAbstractButton::clicked, this, [this, edit_apps] {
		Look look = look_of(this);
		auto *popup = new Popup(edit_apps);
		popup->box->setContentsMargins(12, 12, 12, 12);
		popup->box->setSpacing(6);
		auto *title = new QLabel(T("Apps that save into one folder"));
		title->setObjectName("mrRowTitle");
		popup->box->addWidget(title);
		auto *list_box = new QVBoxLayout();
		list_box->setSpacing(2);
		popup->box->addLayout(list_box);
		auto fill = std::make_shared<std::function<void()>>();
		*fill = [this, list_box, fill] {
			while (list_box->count()) {
				QLayoutItem *item = list_box->takeAt(0);
				if (item->widget())
					item->widget()->deleteLater();
				delete item;
			}
			for (auto &name : plugin->settings().app_other_names) {
				auto *line = new QWidget();
				auto *row = new QHBoxLayout(line);
				row->setContentsMargins(4, 0, 0, 0);
				row->addWidget(new QLabel(qs(name)), 1);
				auto *remove = new Button({}, G_CLOSE, Button::Icon);
				remove->setToolTip(T("Remove"));
				row->addWidget(remove);
				list_box->addWidget(line);
				connect(remove, &QAbstractButton::clicked, this, [this, name, fill] {
					commit([&](Settings &next) { std::erase(next.app_other_names, name); });
					(*fill)();
				});
			}
			if (plugin->settings().app_other_names.empty())
				list_box->addWidget(hint_label(T("No apps yet")));
		};
		(*fill)();
		auto *add_line = new QHBoxLayout();
		auto *add = new QLineEdit();
		add->setPlaceholderText(T("App name, as it appears in clip names"));
		add->setMinimumWidth(240);
		auto *recent = new Button({}, G_ADD, Button::Icon);
		recent->setToolTip(T("Add from recent apps"));
		add_line->addWidget(add, 1);
		add_line->addWidget(recent);
		popup->box->addLayout(add_line);
		auto add_name = [this, fill](const QString &raw) {
			QString value = raw.trimmed();
			if (value.isEmpty())
				return;
			if (value.contains('>') || value.contains('\\') || value.contains('/') || value.contains(':')) {
				QMessageBox::warning(this, "Moment Replays", T("Use app names only: no paths and none of > / \\ :"));
				return;
			}
			commit([&](Settings &next) {
				if (std::find(next.app_other_names.begin(), next.app_other_names.end(), value.toStdString()) == next.app_other_names.end())
					next.app_other_names.push_back(value.toStdString());
			});
			(*fill)();
		};
		connect(add, &QLineEdit::returnPressed, this, [add, add_name] {
			add_name(add->text());
			add->clear();
		});
		connect(recent, &QAbstractButton::clicked, this, [this, recent, add_name] {
			auto *menu = new Popup(recent);
			for (auto &exe : plugin->recent_apps()) {
				QString name = qs(exe_stem(exe));
				auto *item = new MenuItem(name);
				menu->box->addWidget(item);
				connect(item, &QAbstractButton::clicked, this, [menu, add_name, name] {
					add_name(name);
					menu->close_animated();
				});
			}
			if (plugin->recent_apps().empty())
				menu->box->addWidget(hint_label(T("No apps seen yet")));
			menu->open();
		});
		auto *folder_line = new QHBoxLayout();
		folder_line->setContentsMargins(0, 6, 0, 0);
		auto *into = new QLabel(T("Folder name"));
		into->setObjectName("mrSub");
		auto *folder = new QLineEdit(qs(plugin->settings().app_other_folder));
		folder_line->addWidget(into);
		folder_line->addWidget(folder, 1);
		popup->box->addLayout(folder_line);
		connect(folder, &QLineEdit::editingFinished, this, [this, folder] {
			std::string name = folder->text().trimmed().toStdString();
			if (!valid_app_folder(name)) {
				folder->setText(qs(plugin->settings().app_other_folder));
				QMessageBox::warning(this, T("Folder name"), T("Enter a single valid Windows folder name."));
				return;
			}
			commit([&](Settings &next) { next.app_other_folder = name; });
		});
		popup->closed = [this] { refresh(); };
		(void)look;
		popup->open();
	});

	refreshers.push_back([=, this] {
		if (!on_page(Saving))
			return;
		Look look = look_of(this);
		const Settings &now = plugin->settings();
		auto problems = plugin->folder_problems();
		for (auto &update : live)
			update();
		auto folder_sub = [&](const Row &row, const char *key, const std::string &value, const QString &tail) {
			std::string shown = value.empty() ? path_u8(plugin->base_path()) : value;
			show_path(row.sub, qs(shown), {}, tail);
			row.sub->show();
			auto found = problems.find(key);
			row.set_note(found != problems.end() ? folder_problem_text(found->second) : QString(), look.warn);
			row.widget->setProperty("warn", found != problems.end());
			row.widget->style()->unpolish(row.widget);
			row.widget->style()->polish(row.widget);
		};
		folder_sub(alternative, "clips_override_path", now.clips_override_path, {});
		folder_sub(separate, "recording_alt_folder", now.recording_alt_folder, T(", any drive"));
		show_path(obs_record.sub, native(plugin->obs_recording_path()), {}, T(", the clips folder"));
		obs_record.sub->show();

		fs::path base_folder = plugin->base_path();
		QString game = now.clips_naming_mode == 2 ? T("<scene>") : T("<game>");
		show_path(base.sub, qs(path_u8(base_folder)), game);
		base.sub->show();
		QStorageInfo storage(qs(path_u8(base_folder)));
		QString note = T("Each game or scene gets its own folder inside. OBS saves here too.");
		if (storage.isValid() && storage.bytesAvailable() > 0)
			note += " " + T("%1 GB free").arg(storage.bytesAvailable() / (1024ll * 1024 * 1024));
		auto found = problems.find("clips_base_path");
		bool apart = !now.clips_base_path.empty() &&
			     casefold(now.clips_base_path) != casefold(plugin->obs_recording_path());
		use_for_obs->setVisible(apart);
		if (found != problems.end())
			base.set_note(folder_problem_text(found->second), look.warn);
		else if (apart)
			base.set_note(T("OBS still saves to %1").arg(short_path(native(plugin->obs_recording_path()), 40)), look.warn);
		else
			base.set_note(note, look.muted);
		base.widget->setProperty("warn", found != problems.end());
		base.widget->style()->unpolish(base.widget);
		base.widget->style()->polish(base.widget);
		by->set_current(now.clips_create_links ? 1 : 0, true);
		QString links = qs(now.clips_links_folder_path);
		links_info->setVisible(now.clips_create_links);
		links_info->setText(T("%1 gets a link to every clip, from all games, not a copy. Explorer shows the size in both folders, "
				      "but the disk keeps the clip once. To free the space, delete it in both folders.")
					    .arg("<b>" + QDir(links).dirName().toHtmlEscaped() + "</b>"));
		auto links_problem = problems.find("clips_links_folder_path");
		if (now.clips_create_links && links_problem != problems.end())
			links_info->setText(QString("<span style='color:%1'>%2</span>").arg(look.warn.name(), folder_problem_text(links_problem->second)));

		QStringList names;
		for (auto &name : now.app_other_names)
			names << QString("<span style='background:%1;color:%2'>&nbsp;%3&nbsp;</span>")
					 .arg(look.card_line.name(), look.text2.name(), qs(name).toHtmlEscaped());
		chips->setText((names.isEmpty() ? QString("<span style='color:%1'>%2</span>").arg(look.muted.name(), T("No apps yet"))
						: names.join("&nbsp;")) +
			       QString("&nbsp;&nbsp;<span style=\"color:%1;font-family:'Segoe Fluent Icons','Segoe MDL2 Assets'\">%2</span>"
				       "&nbsp;&nbsp;<span style=\"font-family:'Cascadia Mono',Consolas;font-size:12px;color:%3\">%4</span>")
				       .arg(look.muted.name(), QString(QChar(G_ARROW_RIGHT)), look.text2.name(), qs(now.app_other_folder).toHtmlEscaped()));
	});
	return page;
}

} // namespace mr
