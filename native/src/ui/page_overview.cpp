// Overview (C1): whether clips can be saved and with which keys, the two clip extras, the latest clip and the
// ones before it. A problem turns the status card amber and puts its fix on the button.
#include "window.h"
#include "kit.h"
#include "parts.h"
#include "texts.h"
#include "obs/plugin.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QPainter>
#include <QSettings>
#include <QStyle>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace mr {
namespace {

// The round state mark of the status card: a check on green, or a warning on amber.
class StateDisc : public QWidget {
public:
	StateDisc() { setFixedSize(40, 40); }
	void set(bool fine)
	{
		ok = fine;
		update();
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		Look look = look_of(this);
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(Qt::NoPen);
		painter.setBrush(ok ? look.ok_fill : mix(look.card, look.warn, 0.16));
		painter.drawEllipse(QRectF(rect()));
		painter.setFont(icon_font(16));
		painter.setPen(ok ? look.ok : look.warn);
		painter.drawText(rect(), Qt::AlignCenter, QString(QChar(ok ? G_OK : G_WARNING)));
	}

private:
	bool ok = true;
};

// The Clip info tile's picture: a tiny clip card with its game, a marked line and its tracks.
class InfoArt : public QWidget {
public:
	InfoArt() { setFixedSize(88, 50); }

protected:
	void paintEvent(QPaintEvent *) override
	{
		Look look = look_of(this);
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(QPen(look.card_line, 1));
		painter.setBrush(QColor("#17181D"));
		painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 5, 5);
		painter.setFont(text_font(11, 600));
		painter.setPen(look.text);
		painter.drawText(QRectF(8, 5, 76, 15), Qt::AlignLeft | Qt::AlignVCenter, "Deadlock");
		painter.fillRect(QRectF(8, 25, 72, 2), look.control);
		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor("#2FB39C"));
		for (double x : {30.0, 54.0})
			painter.drawRoundedRect(QRectF(x, 21, 2.5, 10), 1, 1);
		painter.setFont(text_font(10));
		painter.setPen(look.muted);
		painter.drawText(QRectF(8, 32, 76, 14), Qt::AlignLeft | Qt::AlignVCenter, T("4 tracks"));
	}
};

// Is Moment Player on this PC? Its media-client key or its installed launcher.
bool moment_player_found()
{
	if (test_mode() && qEnvironmentVariableIsSet("MOMENT_REPLAYS_TEST_NO_PLAYER")) // live_test.py: the notice on a PC that has it
		return false;
	QSettings clients("HKEY_CURRENT_USER\\Software\\Clients\\Media", QSettings::NativeFormat);
	if (clients.childGroups().contains("Moment Player", Qt::CaseInsensitive))
		return true;
	QString local = qEnvironmentVariable("LOCALAPPDATA");
	return !local.isEmpty() && QFileInfo::exists(local + "\\MomentSuite.MomentPlayer\\current\\MomentPlayer.exe");
}

QPixmap preview_of(const LastClip &clip)
{
	QPixmap saved = clip.preview.empty() ? QPixmap() : QPixmap(qs(clip.preview));
	return saved.isNull() ? explorer_thumbnail(qs(clip.path), 256) : saved;
}

QString size_text(uint64_t bytes, const QLocale &locale)
{
	if (bytes >= 1024ull * 1024 * 1024)
		return T("%1 GB").arg(locale.toString(bytes / (1024.0 * 1024 * 1024), 'f', 1));
	return T("%1 MB").arg(bytes / (1024 * 1024));
}

// "Deadlock" from "D:\Clips\Deadlock\Deadlock_09.12.2026_21-14-02.mp4": the clip's folder is its game or scene.
QString game_of(const LastClip &clip)
{
	return QFileInfo(qs(clip.path)).dir().dirName();
}

} // namespace

QWidget *SettingsWindow::page_overview()
{
	Look look = look_of(this);
	QVBoxLayout *body;
	QWidget *page = page_of(T("Overview"), body);
	body->setSpacing(0);

	// ---- status
	auto *status = new Card();
	auto *top = new QWidget();
	auto *top_line = new QHBoxLayout(top);
	top_line->setContentsMargins(18, 16, 16, 16);
	top_line->setSpacing(16);
	auto *disc = new StateDisc();
	top_line->addWidget(disc, 0, Qt::AlignVCenter);
	auto *top_texts = new QVBoxLayout();
	top_texts->setSpacing(4);
	auto *state_title = new QLabel();
	state_title->setWordWrap(true); // long languages: the title wraps, the button keeps its one line
	state_title->setStyleSheet(QString("font-size:16px;font-weight:600;color:%1").arg((look.dark ? QColor(Qt::white) : look.text).name()));
	auto *keys_line = new InlineKeys();
	auto *state_sub = new QLabel();
	state_sub->setObjectName("mrSub");
	state_sub->setWordWrap(true);
	state_sub->setStyleSheet(QString("font-size:13px;color:%1").arg(look.text2.name()));
	top_texts->addWidget(state_title);
	top_texts->addWidget(keys_line);
	top_texts->addWidget(state_sub);
	top_line->addLayout(top_texts, 1);
	auto *action = new Button({}, G_SAVE, Button::Primary);
	top_line->addWidget(action, 0, Qt::AlignVCenter);
	status->add(top);

	auto *facts = new QWidget();
	auto *facts_line = new QHBoxLayout(facts);
	facts_line->setContentsMargins(18, 9, 12, 9);
	facts_line->setSpacing(6);
	auto fact = [&](ushort glyph) {
		facts_line->addWidget(glyph_label(glyph, look.muted, 14));
		auto *name = new QLabel();
		auto *value = new QLabel();
		value->setStyleSheet(QString("color:%1").arg(look.muted.name()));
		facts_line->addWidget(name);
		facts_line->addWidget(value);
		facts_line->addSpacing(18);
		return std::pair{name, value};
	};
	auto [scene_name, scene_value] = fact(G_GAME);
	auto [today_name, today_value] = fact(G_VIDEO);
	today_name->setText(T("Today"));
	auto *folder = new QLabel();
	folder->setTextFormat(Qt::RichText);
	folder->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	folder->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	folder->setMinimumWidth(120);
	facts_line->addWidget(folder, 1);
	auto *open_folder = new Button({}, G_OPEN_FOLDER, Button::Icon);
	open_folder->setToolTip(T("Open the clips folder"));
	open_folder->setAccessibleName(T("Open the clips folder"));
	facts_line->addWidget(open_folder);
	status->add(facts);
	body->addWidget(status);
	connect(open_folder, &QAbstractButton::clicked, this, [this] {
		if (!test_mode())
			QDesktopServices::openUrl(QUrl::fromLocalFile(qs(path_u8(plugin->base_path()))));
	});

	// ---- the two extras
	body->addSpacing(10);
	auto *tiles = new QHBoxLayout();
	tiles->setSpacing(12);
	auto tile = [&](QWidget *art, const QString &title, bool Settings::*field, const QString &tag = {}) {
		auto *card = new Card();
		auto *holder = new QWidget();
		auto *line = new QHBoxLayout(holder);
		line->setContentsMargins(12, 12, 14, 12);
		line->setSpacing(12);
		line->addWidget(art, 0, Qt::AlignVCenter);
		auto *texts = new QVBoxLayout();
		texts->setSpacing(1);
		auto *name = new QLabel(title);
		name->setObjectName("mrRowTitle");
		if (tag.isEmpty()) {
			name->setWordWrap(true);
			texts->addWidget(name);
		} else { // the tag follows the title, or drops under it where the line is short
			auto *title_line = new FlowLayout(6);
			title_line->addWidget(name);
			title_line->addWidget(tag_label(tag, true));
			texts->addLayout(title_line);
		}
		line->addLayout(texts, 1);
		auto *toggle = new ToggleSwitch();
		toggle->set_checked_quietly(plugin->settings().*field);
		toggle->setAccessibleName(title);
		line->addWidget(toggle, 0, Qt::AlignVCenter);
		connect(toggle, &ToggleSwitch::toggled, this, [this, field](bool on) { commit([&](Settings &next) { next.*field = on; }); });
		card->add(holder);
		tiles->addWidget(card, 1);
		return texts;
	};
	auto *keys_art = new QLabel();
	keys_art->setFixedSize(88, 50);
	QPixmap overlay(qs(path_u8(plugin->env().data_dir / "Moment_Input_Overlay.png")));
	if (!overlay.isNull())
		keys_art->setPixmap(overlay.scaled(88, 50, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation).copy(0, 0, 88, 50));
	keys_art->setStyleSheet(QString("background:#111214;border-radius:5px"));
	QVBoxLayout *keys_texts = tile(keys_art, T("Key presses"), &Settings::record_inputs, T("Moment Player only"));
	auto *keys_state = new QLabel();
	keys_state->setTextFormat(Qt::RichText);
	keys_state->setObjectName("mrSub");
	keys_state->setWordWrap(true);
	auto *recorded = new Button(T("What's recorded"), 0, Button::Link);
	keys_texts->addWidget(keys_state);
	keys_texts->addWidget(recorded, 0, Qt::AlignLeft);
	QVBoxLayout *info_texts = tile(new InfoArt(), T("Clip info"), &Settings::write_moment_metadata);
	auto *info_sub = new QLabel(T("Game, marks, track names") + "\n" + T("Inside every clip"));
	info_sub->setObjectName("mrSub");
	info_sub->setWordWrap(true);
	info_texts->addWidget(info_sub);
	body->addLayout(tiles);

	connect(recorded, &QAbstractButton::clicked, this, [this, recorded] {
		Look look = look_of(this);
		auto *popup = new Popup(recorded);
		popup->box->setContentsMargins(14, 12, 14, 14);
		popup->box->setSpacing(8);
		QPixmap picture(qs(path_u8(plugin->env().data_dir / "Moment_Input_Overlay.png")));
		if (!picture.isNull()) {
			auto *image = new QLabel();
			image->setPixmap(picture.scaledToWidth(300, Qt::SmoothTransformation));
			popup->box->addWidget(image);
		}
		auto *title = new QLabel(T("These keys, and nothing else"));
		title->setObjectName("mrRowTitle");
		popup->box->addWidget(title);
		auto *list = new QLabel("1 2 3 4 5   Q W E R T   A S D F G   Z X C V\nShift  Ctrl  Alt  Space  Tab\n" + T("Mouse buttons"));
		list->setStyleSheet(QString("font-family:'Cascadia Mono',Consolas;font-size:12px;color:%1").arg(look.text2.name()));
		popup->box->addWidget(list);
		auto *note = hint_label(T("Only while a game is the window in front. The desktop, browsers, chats and terminals are left "
					  "out. Key presses are never written to the OBS log."));
		note->setFixedWidth(300);
		popup->box->addWidget(note);
		popup->open();
	});

	// ---- latest clip
	body->addSpacing(18);
	body->addWidget(page_heading(T("Latest clip")));
	body->addSpacing(8);
	auto *latest_card = new Card();
	auto *latest = new QWidget();
	auto *latest_line = new QHBoxLayout(latest);
	latest_line->setContentsMargins(16, 16, 16, 16);
	latest_line->setSpacing(18);
	auto *latest_thumb = new Thumb(QSize(256, 144));
	latest_thumb->setAccessibleName(T("Open"));
	latest_line->addWidget(latest_thumb, 0, Qt::AlignTop);
	auto *latest_texts = new QVBoxLayout();
	latest_texts->setSpacing(2);
	auto *latest_name = new QLabel();
	latest_name->setStyleSheet(QString("font-size:14px;font-weight:600;color:%1").arg((look.dark ? QColor(Qt::white) : look.text).name()));
	latest_name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	auto *latest_when = new QLabel();
	latest_when->setObjectName("mrSub");
	latest_when->setWordWrap(true);
	auto *marks = new MarksBar();
	auto *latest_info = new QLabel();
	latest_info->setObjectName("mrSub");
	latest_info->setWordWrap(true);
	auto *buttons = new QHBoxLayout();
	buttons->setSpacing(8);
	auto *open = new Button(T("Open"), G_PLAY, Button::Primary);
	auto *reveal = new Button(T("Show in folder"), G_OPEN_FOLDER);
	buttons->addWidget(open);
	buttons->addWidget(reveal);
	buttons->addStretch(1);
	latest_texts->addWidget(latest_name);
	latest_texts->addWidget(latest_when);
	latest_texts->addSpacing(14);
	latest_texts->addWidget(marks);
	latest_texts->addWidget(latest_info);
	latest_texts->addStretch(1);
	latest_texts->addLayout(buttons);
	latest_line->addLayout(latest_texts, 1);
	latest_card->add(latest);
	connect(open, &QAbstractButton::clicked, this, [this] { plugin->open_last_video(); });
	connect(latest_thumb, &QAbstractButton::clicked, this, [this] { plugin->open_last_video(); });
	connect(reveal, &QAbstractButton::clicked, this, [this] {
		auto clips = plugin->recent_clips(1);
		if (!clips.empty())
			show_in_folder(qs(clips[0].path));
	});

	// "Moment Player is recommended": under the latest clip while it isn't installed, until closed.
	QWidget *nomp = nullptr;
	if (!plugin->settings().hide_player_hint && !moment_player_found()) {
		nomp = new QWidget();
		auto *nomp_line = new QHBoxLayout(nomp);
		nomp_line->setContentsMargins(16, 12, 12, 14);
		nomp_line->setSpacing(12);
		nomp_line->addWidget(glyph_label(G_INFO, look.accent_light, 16), 0, Qt::AlignTop);
		auto *nomp_text = new PlayerLabel(QString("<b>%1</b><br><span style='color:%2;font-size:12px'>%3</span>")
						     .arg(with_player_logo(T("Moment Player is recommended")), look.muted.name(),
							  with_player_logo(T("It isn't on this PC, so Open plays clips in your default player. Marks, "
									     "key presses and the game timeline show only in Moment Player."))));
		nomp_text->setWordWrap(true);
		nomp_text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		nomp_line->addWidget(nomp_text, 1);
		auto *get = new Button(T("Get Moment Player"));
		get->logo = true;
		auto *hide = new Button({}, G_CLOSE, Button::Icon);
		hide->setToolTip(T("Hide"));
		hide->setAccessibleName(T("Hide"));
		nomp_line->addWidget(get, 0, Qt::AlignVCenter);
		nomp_line->addWidget(hide, 0, Qt::AlignVCenter);
		latest_card->add(nomp);
		connect(get, &QAbstractButton::clicked, this, [] {
			if (!test_mode()) // the installer of the latest release
				QDesktopServices::openUrl(QUrl("https://github.com/Arkanoidvfx/Moment_Player_Update_Feed/releases/latest/download/Setup.exe"));
		});
		connect(hide, &QAbstractButton::clicked, this, [this, nomp] {
			unfold(nomp, false, [this] { commit([](Settings &next) { next.hide_player_hint = true; }); });
		});
	}
	body->addWidget(latest_card);

	// ---- earlier clips
	auto *earlier_title = page_heading(T("Earlier"));
	body->addSpacing(18);
	body->addWidget(earlier_title);
	body->addSpacing(8);
	auto *earlier_row = new QWidget(); // clips the tiles while they slide one slot
	auto *earlier = new QHBoxLayout(earlier_row);
	earlier->setContentsMargins(0, 0, 0, 0);
	earlier->setSpacing(12);
	struct Small {
		Thumb *thumb;
		QLabel *name, *sub;
		QWidget *box;
	};
	std::vector<Small> smalls;
	for (int i = 0; i < 4; i++) {
		auto *box = new QWidget();
		auto *column = new QVBoxLayout(box);
		column->setContentsMargins(0, 0, 0, 0);
		column->setSpacing(2);
		auto *thumb = new Thumb(QSize(162, 91));
		auto *name = new QLabel();
		name->setContentsMargins(0, 6, 0, 0);
		auto *sub = new QLabel();
		sub->setObjectName("mrSub");
		column->addWidget(thumb);
		column->addWidget(name);
		column->addWidget(sub);
		earlier->addWidget(box);
		smalls.push_back({thumb, name, sub, box});
	}
	earlier->addStretch(1);
	body->addWidget(earlier_row);
	// The earlier tiles slide one slot to the right in 320 ms, the newest one in from the left edge.
	auto slide_earlier = [smalls, earlier, earlier_row] {
		earlier->activate();
		std::vector<std::pair<QPointer<QWidget>, QPoint>> homes;
		for (const Small &small : smalls)
			if (small.box->isVisible())
				homes.emplace_back(small.box, small.box->pos());
		int slot = smalls[0].box->width() + earlier->spacing();
		animate(earlier_row, 320, QEasingCurve::OutCubic, [homes, slot](double t) {
			for (auto &[box, home] : homes)
				if (box)
					box->move(home - QPoint(qRound(slot * (1 - t)), 0));
		}, [homes] {
			for (auto &[box, home] : homes)
				if (box)
					box->move(home);
		});
	};
	auto shown_path = std::make_shared<QString>(); // the latest clip on screen, to tell when a new one arrives
	body->addStretch(1);

	refreshers.push_back([=, this] {
		if (!on_page(Overview))
			return;
		const Settings &s = plugin->settings();
		const QLocale locale(qs(s.interface_language));
		bool paused = plugin->paused_by_script();
		bool buffer_on = obs_frontend_replay_buffer_active();
		auto problems = plugin->folder_problems();
		int seconds = plugin->replay_buffer_seconds();
		QString save_key = qs(plugin->obs_key_text({"OBSBasic.SaveReplayBuffer", "ReplayBuffer.Save"})).split(", ").value(0);
		QString short_key = qs(plugin->hotkey_text("save_buffer_half")).split(", ").value(0);

		// The state: the first thing that stops clips, with its fix; else ready, with the keys.
		action->disconnect(this);
		QString title, sub;
		bool fine = false;
		if (paused) {
			title = T("The old Moment Replays script is still loaded, so the plugin is paused");
			sub = T("Remove it in Tools, Scripts (select Moment_Replays.py, press the minus button) and the plugin takes over by itself.");
			action->hide();
		} else if (problems.count("clips_base_path")) {
			title = T("The clips folder can't be used");
			sub = folder_problem_text(problems.at("clips_base_path"));
			action->setText(T("Choose a folder"));
			action->set_glyph(G_FOLDER);
			action->show();
			connect(action, &QAbstractButton::clicked, this, [this] { show_page(Saving); });
		} else if (!buffer_on) {
			title = T("The replay buffer is off");
			sub = T("Clips can't be saved until it runs.");
			action->setText(T("Start replay buffer"));
			action->set_glyph(G_PLAY);
			action->show();
			connect(action, &QAbstractButton::clicked, this, [] { obs_frontend_replay_buffer_start(); });
		} else if (save_key.isEmpty() && short_key.isEmpty()) {
			title = T("No key saves clips yet");
			sub = T("Set one for Save replay; it works in any game.");
			action->setText(T("Set a key"));
			action->set_glyph(G_KEYBOARD);
			action->show();
			connect(action, &QAbstractButton::clicked, this, [this] { show_page(Saving); });
		} else {
			fine = true;
			title = T("Ready to save clips");
			action->setText(T("Save a clip now"));
			action->set_glyph(G_SAVE);
			action->show();
			connect(action, &QAbstractButton::clicked, this, [] { obs_frontend_replay_buffer_save(); });
		}
		action->updateGeometry();
		disc->set(fine);
		status->setProperty("warn", !fine);
		status->style()->unpolish(status);
		status->style()->polish(status);
		state_title->setText(title);
		if (fine) {
			int short_seconds = seconds * s.short_buffer_percent / 100;
			QString line = !save_key.isEmpty() && !short_key.isEmpty()
					       ? T("Press %k0 to save the last %1 s, %k1 for the last %2 s.").arg(seconds).arg(short_seconds)
				       : !save_key.isEmpty() ? T("Press %k0 to save the last %1 s.").arg(seconds)
							     : T("Press %k1 to save the last %1 s.").arg(short_seconds);
			keys_line->set(line, {save_key, short_key});
		}
		keys_line->setVisible(fine);
		state_sub->setText(sub);
		state_sub->setVisible(!fine);

		// facts: scene, today, where the next clip goes
		QString detail = qs(plugin->auto_scene_detail());
		switch (plugin->auto_scene_state()) {
		case AutoSceneState::Off:
			scene_name->setText(T("Auto scene"));
			scene_value->setText(T("off"));
			break;
		case AutoSceneState::On:
			scene_name->setText(detail.isEmpty() ? T("Desktop scene") : T("Game scene"));
			scene_value->setText(detail.isEmpty() ? T("waiting for a game") : detail == "*" ? T("a game") : detail);
			break;
		default:
			scene_name->setText(T("Auto scene"));
			scene_value->setText(T("waiting"));
		}
		std::vector<LastClip> recent = plugin->recent_clips(5);
		int today_count = 0;
		uint64_t today_bytes = 0;
		QDate today = QDate::currentDate();
		for (auto &clip : recent)
			if (QDateTime::fromSecsSinceEpoch((qint64)clip.saved_at).date() == today)
				today_count++, today_bytes += clip.bytes;
		roll_text(today_value, today_count == 0 ? T("no clips yet")
				       : today_count == 1 ? T("1 clip, %1").arg(size_text(today_bytes, locale))
							  : T("%1 clips, %2").arg(today_count).arg(size_text(today_bytes, locale)));
		fs::path base = problems.count("clips_base_path") ? u8path(plugin->obs_recording_path()) : plugin->base_path();
		QString game = recent.empty() ? (s.clips_naming_mode == 2 ? T("<scene>") : T("<game>")) : game_of(recent[0]);
		show_path(folder, qs(path_u8(base)), game);

		// latest
		const LastClip &last = plugin->last_clip();
		bool has = !recent.empty();
		QPixmap latest_picture = has ? preview_of(recent[0]) : QPixmap();
		bool arrived = has && !shown_path->isEmpty() && *shown_path != qs(recent[0].path);
		// A new clip's frame is saved a moment after it: wait for it (it comes with a refresh), so the reveal shows it.
		bool hold = arrived && latest_picture.isNull() &&
			    QDateTime::currentMSecsSinceEpoch() / 1000.0 - recent[0].saved_at < 2.5;
		if (hold)
			QTimer::singleShot(2600, this, [this] { refresh(); });
		bool animated = arrived && !hold && isVisible();
		open->setEnabled(has);
		reveal->setEnabled(has);
		latest_thumb->setEnabled(has);
		marks->setVisible(has);
		if (last.failed && (!has || last.saved_at >= recent[0].saved_at)) {
			latest_thumb->set({}, 0);
			latest_name->setText(T("The last clip could not be moved"));
			latest_when->setText(T("It stays where OBS saved it. See the OBS log for the reason."));
			latest_info->clear();
			marks->hide();
		} else if (!has) {
			latest_thumb->set({}, 0);
			latest_name->setText(T("No clip saved yet"));
			latest_when->setText(save_key.isEmpty() ? T("Save a replay and it shows up here.")
								: T("Press %1 in a game and the clip shows up here.").arg(save_key));
			latest_info->clear();
		} else {
			const LastClip &clip = recent[0];
			if (animated)
				latest_thumb->reveal(latest_picture, clip.duration);
			else if (!hold)
				latest_thumb->set(latest_picture, clip.duration);
			if (!hold)
				*shown_path = qs(clip.path);
			QString name = QFileInfo(qs(clip.path)).fileName();
			latest_name->setText(latest_name->fontMetrics().elidedText(name, Qt::ElideMiddle, std::max(120, latest_name->width())));
			latest_name->setToolTip(QDir::toNativeSeparators(qs(clip.path)));
			latest_when->setText(T("Saved %1").arg(ago(clip.saved_at, locale)) + (clip.short_clip ? ", " + T("short clip") : QString()));
			marks->set(clip.duration, clip.mark_times);
			if (animated)
				marks->pop();
			QStringList parts;
			parts << (clip.marks == 0 ? T("No marks") : clip.marks == 1 ? T("1 mark") : T("%1 marks").arg(clip.marks));
			if (clip.info == "...")
				parts << T("writing clip info...");
			else if (clip.keys)
				parts << T("key presses stored");
			else if (clip.info.empty())
				parts << T("no clip info");
			latest_info->setText(parts.join(", "));
		}

		// earlier
		for (size_t i = 0; i < smalls.size() && !hold; i++) {
			bool shown = i + 1 < recent.size();
			smalls[i].box->setVisible(shown);
			if (!shown)
				continue;
			const LastClip &clip = recent[i + 1];
			smalls[i].thumb->set(preview_of(clip), clip.duration);
			smalls[i].thumb->disconnect(this);
			QString path = qs(clip.path);
			connect(smalls[i].thumb, &QAbstractButton::clicked, this, [path] {
				if (!test_mode())
					QDesktopServices::openUrl(QUrl::fromLocalFile(path));
			});
			smalls[i].name->setText(game_of(clip));
			QString sub = ago(clip.saved_at, locale);
			if (clip.short_clip)
				sub += ", " + T("short clip");
			else if (clip.marks)
				sub += ", " + (clip.marks == 1 ? T("1 mark") : T("%1 marks").arg(clip.marks));
			smalls[i].sub->setText(sub);
		}
		earlier_title->setVisible(recent.size() > 1);
		if (animated && recent.size() > 1)
			slide_earlier();

		// the extras
		keys_state->setText(!s.record_inputs ? T("Off, nothing is recorded")
				    : paused         ? T("Paused")
				    : plugin->keys_recording_now()
					    ? QString("<span style='color:%1'>&#9679;</span>&nbsp;%2").arg(look.ok.name(), T("Recording now"))
					    : T("On, waiting for a game"));
		info_sub->setText(s.write_moment_metadata ? T("Game, marks, track names") + "\n" + T("Inside every clip") : T("Off, no marks in clips"));
	});
	motion_demos.push_back({Overview, "clip", 240, [=] {
		QPixmap fill(256, 144);
		fill.fill(look.accent);
		latest_thumb->reveal(fill, 4);
		marks->show();
		marks->set(4, {0.7, 1.6, 2.5, 3.3});
		marks->pop();
		if (smalls[0].box->isVisible())
			slide_earlier();
	}});
	motion_demos.push_back({Overview, "today", 70, [=] { roll_text(today_value, T("%1 clips, %2").arg(2).arg("9 MB")); }});
	motion_demos.push_back({Overview, "name-wave", 700, [] {}}); // the waving Moment Player name, a moment after 1-overview
	(void)nomp;
	return page;
}

} // namespace mr
