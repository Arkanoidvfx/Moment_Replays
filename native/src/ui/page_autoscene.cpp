// Auto scene: the switch, the two scenes live with what is on air, the last hour, the games it has switched for
// (each may have its own scene), the apps it never switches for, and the timing and black-capture settings.
#include "window.h"
#include "kit.h"
#include "parts.h"
#include "texts.h"
#include "obs/plugin.h"
#include "core/naming.h"

#include <QDateTime>
#include <QEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QSpinBox>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace mr {
namespace {

// A scene's live picture, 16:9, with a message when there is nothing to show.
class ScenePicture : public QWidget {
public:
	ScenePicture() { setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred); }
	void set(const QImage &picture, const QString &text = {})
	{
		image = picture;
		message = text;
		update();
	}
	// The scene that is not on air shows its picture at 70 %, fading there in 280 ms.
	void set_idle(bool idle)
	{
		double target = idle ? 0.7 : 1.0;
		if (target == goal)
			return;
		goal = target;
		if (run)
			run->stop();
		double from = strength;
		run = animate(this, 280, QEasingCurve::OutCubic, [this, from, target](double t) {
			strength = from + (target - from) * t;
			update();
		});
	}
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override { return width * 9 / 16; }
	QSize sizeHint() const override { return {290, 163}; }

protected:
	void paintEvent(QPaintEvent *) override
	{
		Look look = look_of(this);
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setRenderHint(QPainter::SmoothPixmapTransform);
		QPainterPath clip;
		clip.addRoundedRect(QRectF(rect()), 6, 6);
		painter.setClipPath(clip);
		painter.fillRect(rect(), look.field);
		if (!image.isNull()) {
			QSize size = image.size().scaled(this->size(), Qt::KeepAspectRatioByExpanding);
			painter.setOpacity(strength);
			painter.drawImage(QRect(QPoint((width() - size.width()) / 2, (height() - size.height()) / 2), size), image);
		} else {
			painter.setPen(look.faint);
			painter.setFont(text_font(12));
			painter.drawText(rect().adjusted(16, 0, -16, 0), Qt::AlignCenter | Qt::TextWordWrap,
					 message.isEmpty() ? T("No picture yet") : message);
		}
	}

private:
	QImage image;
	QString message;
	double strength = 1, goal = 1;
	QPointer<QVariantAnimation> run;
};

// The blue "on air" frame: one frame that slides from one scene card to the other in 280 ms.
class AirFrame : public QWidget {
public:
	explicit AirFrame(QWidget *parent) : QWidget(parent)
	{
		setAttribute(Qt::WA_TransparentForMouseEvents);
		hide();
	}
	void follow(QWidget *card) // nullptr: nothing on air
	{
		if (card == target)
			return;
		QWidget *from = target;
		target = card;
		if (run)
			run->stop();
		if (!card) {
			hide();
			return;
		}
		QRect end = place(card);
		if (!from || !isVisible() || !window()->isVisible()) {
			setGeometry(end);
			show();
			raise();
			return;
		}
		QRect start = geometry();
		raise();
		run = animate(this, 280, QEasingCurve::OutCubic, [this, start, end](double t) {
			setGeometry(QRect(start.topLeft() + (end.topLeft() - start.topLeft()) * t,
					  start.size() + (end.size() - start.size()) * t));
		});
	}
	QWidget *on() const { return target; }
	void snap() // the cards moved or resized
	{
		if (target && !run)
			setGeometry(place(target));
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(QPen(look_of(this).accent_light, 2));
		painter.setBrush(Qt::NoBrush);
		painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 6, 6);
	}

private:
	QRect place(QWidget *card) const { return QRect(card->mapTo(parentWidget(), QPoint(0, 0)), card->size()); }
	QPointer<QWidget> target;
	QPointer<QVariantAnimation> run;
};

// Keeps the air frame on its card when the layout moves the cards.
class SnapAir : public QObject {
public:
	SnapAir(AirFrame *frame) : QObject(frame), frame(frame) {}
	bool eventFilter(QObject *, QEvent *event) override
	{
		if (event->type() == QEvent::Move || event->type() == QEvent::Resize)
			frame->snap();
		return false;
	}

private:
	AirFrame *frame;
};

// The last hour: the Game scene in blue, Desktop in grey, other scenes darker; four times under it.
class HourBar : public QWidget {
public:
	HourBar() { setFixedHeight(34); }
	std::deque<SceneMoment> moments;

protected:
	void paintEvent(QPaintEvent *) override
	{
		Look look = look_of(this);
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		double now = (double)QDateTime::currentSecsSinceEpoch(), start = now - 3600;
		QRectF bar(0, 0, width(), 10);
		painter.setPen(Qt::NoPen);
		painter.setBrush(look.field);
		painter.drawRoundedRect(bar, 3, 3);
		for (size_t i = 0; i < moments.size(); i++) {
			double from = std::max(moments[i].at, start), to = i + 1 < moments.size() ? moments[i + 1].at : now;
			if (to <= start)
				continue;
			double x0 = (from - start) / 3600 * width(), x1 = (to - start) / 3600 * width();
			QColor color = moments[i].kind == 1 ? QColor("#3D63DD") : moments[i].kind == 0 ? QColor("#4A4F5C") : look.control;
			painter.setBrush(color);
			painter.drawRoundedRect(QRectF(x0, 0, std::max(1.0, x1 - x0 - 2), 10), 2, 2);
		}
		painter.setPen(look.faint);
		painter.setFont(text_font(11));
		for (int i = 0; i < 4; i++) {
			QString time = QDateTime::fromSecsSinceEpoch((qint64)(start + i * 1200)).toString("HH:mm");
			int flags = i == 0 ? Qt::AlignLeft : i == 3 ? Qt::AlignRight : Qt::AlignHCenter;
			QRectF box(i == 0 ? 0 : i == 3 ? width() - 60 : width() * i / 3.0 - 30, 16, 60, 16);
			painter.drawText(box, flags | Qt::AlignVCenter, time);
		}
	}
};

// Looks like the scene pickers beside it, but opens a list with reasons instead of a plain drop-down.
class CapturePicker : public QComboBox {
public:
	std::function<void()> on_open;
	void set(const QString &text)
	{
		clear();
		addItem(text);
	}
	void showPopup() override
	{
		if (on_open)
			on_open();
	}
};

// A whole row that is one button: sized by what it holds, lit on hover.
class RowButton : public QAbstractButton {
public:
	RowButton() { setCursor(Qt::PointingHandCursor); }
	QSize sizeHint() const override { return layout() ? layout()->sizeHint() : QSize(); }
	QSize minimumSizeHint() const override { return layout() ? layout()->minimumSize() : QSize(); }

protected:
	void enterEvent(QEnterEvent *) override { update(); }
	void leaveEvent(QEvent *) override { update(); }
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		if (underMouse() || shows_focus(this))
			painter.fillRect(rect(), look_of(this).control_hover);
	}
};

QString seen_text(double wall)
{
	if (wall <= 0)
		return T("added, not played yet");
	QDateTime when = QDateTime::fromSecsSinceEpoch((qint64)wall);
	QDate today = QDate::currentDate();
	QString time = when.toString("HH:mm");
	if (when.date() == today)
		return T("today %1").arg(time);
	if (when.date() == today.addDays(-1))
		return T("yesterday %1").arg(time);
	return QLocale().toString(when.date(), QLocale::ShortFormat);
}

QString stem_of(const QString &exe)
{
	return QFileInfo(exe).completeBaseName();
}

} // namespace

QWidget *SettingsWindow::page_autoscene()
{
	Look look = look_of(this);
	QVBoxLayout *body;
	QWidget *page = page_of(T("Auto scene"), body);
	const Settings &s = plugin->settings();

	// ---- the switch and the two scenes
	auto *main = new Card();
	Row automatic = make_row(T("Switch scenes for me"), T("Game while a game is in front, Desktop when you leave it"), G_MONITOR);
	auto *why = new Button(T("Why it's steadier than OBS's own switcher"), 0, Button::Link);
	automatic.texts->addWidget(why, 0, Qt::AlignLeft);
	auto *paused_note = new QLabel(T("Paused: another OBS is open. Switching resumes when it closes."));
	paused_note->setStyleSheet(QString("color:%1;font-size:12px").arg(look.warn.name()));
	paused_note->setWordWrap(true);
	automatic.texts->addWidget(paused_note);
	auto *toggle = new ToggleSwitch();
	toggle->set_checked_quietly(s.auto_scene_enabled);
	toggle->setAccessibleName(T("Switch scenes for me"));
	automatic.controls->addWidget(toggle);
	automatic.line->setAlignment(automatic.controls, Qt::AlignTop);
	main->add(automatic.widget);
	connect(toggle, &ToggleSwitch::toggled, this, [this](bool on) {
		commit([&](Settings &next) { next.auto_scene_enabled = on; });
		refresh();
	});

	auto *scenes = new QWidget();
	auto *scenes_box = new QVBoxLayout(scenes);
	scenes_box->setContentsMargins(16, 2, 16, 14);
	scenes_box->setSpacing(12);
	auto *pair = new QHBoxLayout();
	pair->setSpacing(10);
	struct Side {
		QFrame *frame;
		QLabel *name, *state;
		ScenePicture *picture;
	};
	auto picker_row = [&](QVBoxLayout *box, const QString &label, QWidget *control) {
		auto *line = new QHBoxLayout();
		line->setSpacing(10);
		auto *text = new QLabel(label);
		text->setStyleSheet(QString("color:%1").arg(look.muted.name()));
		text->setFixedWidth(64);
		line->addWidget(text);
		line->addWidget(control, 1);
		box->addLayout(line);
	};
	// A scene picker that writes its setting when picked or typed (OBS scenes may be renamed meanwhile).
	auto scene_picker = [&](ScenePicker::Names names, std::string Settings::*field) {
		auto *combo = new ScenePicker(plugin, names, qs(s.*field));
		auto sync = [this, combo, field] {
			const QString saved = qs(plugin->settings().*field);
			if (!combo->edited && (combo->currentText() != saved || combo->itemText(combo->currentIndex()) != saved))
				combo->select_name(saved);
		};
		auto store = [this, combo, field, sync] {
			const QString value = combo->currentText();
			const std::string text = (combo->findText(value) < 0 ? value.trimmed() : value).toStdString();
			combo->edited = false;
			if (!text.empty() && text != plugin->settings().*field)
				commit([&](Settings &next) { next.*field = text; });
			sync();
		};
		connect(plugin, &Plugin::state_changed, combo, sync);
		connect(combo, &QComboBox::activated, combo, store);
		connect(combo->lineEdit(), &QLineEdit::editingFinished, combo, [combo, store] {
			if (combo->edited)
				store();
		});
		return combo;
	};
	auto side = [&](const QString &title) {
		auto *frame = new QFrame();
		frame->setObjectName("mrScene");
		auto *box = new QVBoxLayout(frame);
		box->setContentsMargins(10, 10, 10, 10);
		box->setSpacing(8);
		auto *head = new QHBoxLayout();
		auto *name = new QLabel(title);
		name->setObjectName("mrRowTitle");
		auto *state = new QLabel();
		state->setTextFormat(Qt::RichText);
		head->addWidget(name);
		head->addStretch(1);
		head->addWidget(state);
		box->addLayout(head);
		auto *picture = new ScenePicture();
		box->addWidget(picture);
		pair->addWidget(frame, 1);
		return Side{frame, name, state, picture};
	};
	Side game_side = side(T("Game"));
	auto *game_box = static_cast<QVBoxLayout *>(game_side.frame->layout());
	picker_row(game_box, T("Scene"), scene_picker(&Plugin::scene_names, &Settings::auto_scene_game));
	auto *capture = new CapturePicker();
	capture->setAccessibleName(T("Capture"));
	picker_row(game_box, T("Capture"), capture);

	auto *arrows = new QVBoxLayout();
	arrows->setSpacing(0);
	arrows->addStretch(1);
	arrows->addWidget(glyph_label(G_ARROW_RIGHT, look.faint, 14));
	arrows->addWidget(glyph_label(0xE72B, look.faint, 14)); // Segoe Fluent "Back": the arrow home
	arrows->addStretch(1);
	pair->insertLayout(1, arrows);

	Side desktop_side = side(T("Desktop"));
	auto *desktop_box = static_cast<QVBoxLayout *>(desktop_side.frame->layout());
	picker_row(desktop_box, T("Scene"), scene_picker(&Plugin::scene_names, &Settings::auto_scene_desktop));
	desktop_box->addStretch(1);
	scenes_box->addLayout(pair);
	auto *air_frame = new AirFrame(scenes);
	auto *snap = new SnapAir(air_frame);
	for (QWidget *card : {game_side.frame, desktop_side.frame})
		card->installEventFilter(snap);
	motion_demos.push_back({AutoScene, "air", 140, [=] {
		bool to_game = air_frame->on() != game_side.frame;
		air_frame->follow(to_game ? game_side.frame : desktop_side.frame);
		game_side.picture->set_idle(!to_game);
		desktop_side.picture->set_idle(to_game);
	}});

	auto *status = new QLabel();
	status->setTextFormat(Qt::RichText);
	status->setWordWrap(true);
	scenes_box->addWidget(status);
	main->add(scenes);

	// the last hour
	auto *hour = new QWidget();
	auto *hour_box = new QVBoxLayout(hour);
	hour_box->setContentsMargins(16, 12, 16, 12);
	hour_box->setSpacing(10);
	auto *hour_head = new QHBoxLayout();
	auto *hour_title = new QLabel(T("Last hour"));
	hour_title->setObjectName("mrRowTitle");
	auto *legend = new QLabel();
	legend->setTextFormat(Qt::RichText);
	legend->setStyleSheet(QString("font-size:12px;color:%1").arg(look.muted.name()));
	hour_head->addWidget(hour_title);
	hour_head->addStretch(1);
	hour_head->addWidget(legend);
	hour_box->addLayout(hour_head);
	auto *bar = new HourBar();
	hour_box->addWidget(bar);
	main->add(hour);
	body->addWidget(main);

	connect(why, &QAbstractButton::clicked, this, [this, why] {
		Look look = look_of(this);
		auto *popup = new Popup(why);
		popup->box->setContentsMargins(16, 14, 16, 16);
		popup->box->setSpacing(10);
		auto *title = new QLabel(T("Steadier than OBS's own switcher"));
		title->setObjectName("mrRowTitle");
		popup->box->addWidget(title);
		auto *grid = new QGridLayout();
		grid->setHorizontalSpacing(18);
		grid->setVerticalSpacing(8);
		auto head = [&](const QString &text, int column) {
			auto *label = new QLabel(text);
			label->setStyleSheet(QString("font-size:12px;font-weight:600;color:%1").arg(look.muted.name()));
			grid->addWidget(label, 0, column);
		};
		head(T("OBS Automatic Scene Switcher"), 1);
		head(T("Switch scenes for me"), 2);
		const QString back_s = QLocale().toString(plugin->settings().auto_scene_back_ms / 1000.0, 'g', 3);
		const std::array<std::array<QString, 3>, 5> rows = {{
			{T("Finding games"), T("A rule for each window title you type in"), T("Finds games by itself, new ones too")},
			{T("Game scene"), T("Switches when a title matches, even before the game is captured"),
			 T("Only once Game Capture shows the game")},
			{T("Alt+Tab"), T("Switches away right away"), T("Waits %1 s before going back to Desktop").arg(back_s)},
			{T("Black capture"), T("Stays on the black scene"), T("Goes back to Desktop and hooks the game again")},
			{T("Your own scenes"), T("Can switch away from BRB"), T("Leaves BRB and other scenes alone")},
		}};
		for (int i = 0; i < (int)rows.size(); i++) {
			auto *name = new QLabel(rows[i][0]);
			name->setStyleSheet("font-weight:600");
			auto *theirs = new QLabel(rows[i][1]);
			theirs->setStyleSheet(QString("font-size:12px;color:%1").arg(look.muted.name()));
			auto *ours = new QLabel(rows[i][2]);
			ours->setStyleSheet(QString("font-size:12px;color:%1").arg(look.text.name()));
			for (QLabel *label : {theirs, ours}) {
				label->setWordWrap(true);
				label->setFixedWidth(190);
			}
			grid->addWidget(name, i + 1, 0, Qt::AlignTop);
			grid->addWidget(theirs, i + 1, 1, Qt::AlignTop);
			grid->addWidget(ours, i + 1, 2, Qt::AlignTop);
		}
		popup->box->addLayout(grid);
		popup->open();
	});

	capture->on_open = [this, capture] {
		auto *popup = new Popup(capture);
		const std::string scene = plugin->settings().auto_scene_game;
		bool any = false;
		for (auto &found : plugin->capture_sources(scene)) {
			bool game = found.kind == "game_capture";
			auto *item = new MenuItem(qs(found.name), game ? QString()
								       : found.kind == "monitor_capture"
									       ? T("Display Capture shows the whole screen, not which game runs")
									       : T("Window Capture can't see fullscreen games"));
			item->glyph = game ? G_GAME : G_MONITOR;
			item->current = game && found.name == plugin->settings().auto_scene_game_source;
			item->setEnabled(game);
			popup->box->addWidget(item);
			any = any || game;
			if (game)
				connect(item, &QAbstractButton::clicked, this, [this, popup, name = found.name] {
					commit([&](Settings &next) { next.auto_scene_game_source = name; }, true);
					popup->close_animated();
					refresh();
				});
		}
		if (!any)
			popup->box->addWidget(hint_label(T("No Game Capture in this scene")));
		auto *note = hint_label(T("Only Game Capture tells auto scene which game is running."));
		note->setContentsMargins(8, 6, 8, 2);
		popup->box->addWidget(note);
		popup->open();
	};

	// ---- games
	body->addSpacing(10);
	auto *games_head = page_heading(T("Games"));
	games_head->setTextFormat(Qt::RichText);
	body->addWidget(games_head);
	auto *games = new Card();
	auto *games_holder = new QWidget();
	auto *games_list = new QVBoxLayout(games_holder);
	games_list->setContentsMargins(0, 0, 0, 0);
	games_list->setSpacing(0);
	games->add(games_holder);
	auto *add_game = new RowButton();
	add_game->setAccessibleName(T("Add a game it missed"));
	auto *add_line = new QHBoxLayout(add_game);
	add_line->setContentsMargins(14, 10, 14, 10);
	add_line->setSpacing(12);
	auto *add_tile = glyph_label(G_ADD, look.muted, 16);
	add_tile->setFixedSize(96, 45);
	add_tile->setAlignment(Qt::AlignCenter);
	add_tile->setStyleSheet(add_tile->styleSheet() + QString(";border:1px dashed %1;border-radius:5px").arg(look.field_line.name()));
	add_line->addWidget(add_tile);
	auto *add_texts = new QLabel(QString("<b>%1</b><br><span style='color:%2;font-size:12px'>%3</span>")
					     .arg(T("Add a game it missed").toHtmlEscaped(), look.muted.name(),
						  T("Pick it from the windows open now").toHtmlEscaped()));
	add_texts->setAttribute(Qt::WA_TransparentForMouseEvents);
	add_line->addWidget(add_texts, 1);
	games->add(add_game);
	body->addWidget(games);
	connect(add_game, &QAbstractButton::clicked, this, [this, add_game] {
		auto *popup = new Popup(add_game);
		auto *title = new QLabel(T("Windows open now"));
		title->setContentsMargins(8, 2, 8, 4);
		title->setObjectName("mrRowTitle");
		popup->box->addWidget(title);
		const Settings &now = plugin->settings();
		auto in = [](const std::vector<std::string> &list, const QString &stem) {
			return std::any_of(list.begin(), list.end(), [&](auto &name) { return qs(name).compare(stem, Qt::CaseInsensitive) == 0; });
		};
		for (auto &window : plugin->open_windows()) {
			QString exe = qs(window.exe), stem = stem_of(exe);
			bool game = in(now.auto_scene_games, stem) ||
				    std::any_of(plugin->games_seen().begin(), plugin->games_seen().end(),
						[&](auto &seen) { return stem_of(qs(seen.exe)).compare(stem, Qt::CaseInsensitive) == 0; });
			bool never = in(now.app_other_names, stem) || in(now.app_other_names, qs(plugin->app_name(window.exe)));
			QString title = qs(window.title);
			auto *item = new MenuItem(title.size() > 48 ? title.left(46) + "..." : title,
						  QFileInfo(exe).fileName() + (game ? ", " + T("Already a game") : never ? ", " + T("Never switch for") : QString()));
			item->picture = game_art(exe).picture;
			item->setEnabled(!game && !never);
			popup->box->addWidget(item);
			connect(item, &QAbstractButton::clicked, this, [this, popup, exe, stem] {
				commit([&](Settings &next) { next.auto_scene_games.push_back(stem.toStdString()); });
				plugin->remember_game(exe.toStdString(), false);
				popup->close_animated();
				refresh();
			});
		}
		auto *note = hint_label(T("The one you pick switches to Game from now on."));
		note->setContentsMargins(8, 6, 8, 2);
		popup->box->addWidget(note);
		popup->open();
	});

	// ---- apps
	body->addSpacing(10);
	body->addWidget(page_heading(T("Apps")));
	auto *apps = new Card();
	Row never = make_row(T("Never switch for"), T("These stay on Desktop, even in fullscreen"), G_BLOCK);
	auto *chips = new QLabel();
	chips->setTextFormat(Qt::RichText);
	chips->setContentsMargins(0, 6, 0, 0);
	chips->setWordWrap(true);
	never.texts->addWidget(chips);
	auto *edit = new Button(T("Edit"));
	never.controls->addWidget(edit);
	apps->add(never.widget);
	body->addWidget(apps);
	connect(edit, &QAbstractButton::clicked, this, [this, edit] {
		auto *popup = new Popup(edit);
		popup->box->setContentsMargins(12, 12, 12, 12);
		popup->box->setSpacing(6);
		auto *title = new QLabel(T("Never switch for"));
		title->setObjectName("mrRowTitle");
		popup->box->addWidget(title);
		popup->box->addWidget(hint_label(T("Their clips also share one folder (Saving, Folder for selected apps).")));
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
				remove->setAccessibleName(T("Remove"));
				row->addWidget(remove);
				list_box->addWidget(line);
				connect(remove, &QAbstractButton::clicked, this, [this, name, fill] {
					commit([&](Settings &next) { std::erase(next.app_other_names, name); });
					(*fill)();
				});
			}
		};
		(*fill)();
		auto *add = new QLineEdit();
		add->setPlaceholderText(T("App name, as it appears in clip names"));
		add->setMinimumWidth(260);
		popup->box->addWidget(add);
		connect(add, &QLineEdit::returnPressed, this, [this, add, fill] {
			QString value = add->text().trimmed();
			if (value.isEmpty())
				return;
			if (value.contains('>') || value.contains('\\') || value.contains('/') || value.contains(':')) {
				shake(add);
				return;
			}
			commit([&](Settings &next) {
				if (std::find(next.app_other_names.begin(), next.app_other_names.end(), value.toStdString()) ==
				    next.app_other_names.end())
					next.app_other_names.push_back(value.toStdString());
			});
			add->clear();
			(*fill)();
		});
		popup->closed = [this] { refresh(); };
		popup->open();
	});

	// ---- timing and fixes
	body->addSpacing(10);
	body->addWidget(page_heading(T("Timing and fixes")));
	auto *timing = new Card();
	Row delay = make_row(T("Back to Desktop after"), T("A quick Alt+Tab keeps the Game scene"), G_CLOCK);
	auto *seconds = new RollingSpin<QDoubleSpinBox>();
	seconds->setRange(0, 30);
	seconds->setSingleStep(0.5);
	seconds->setDecimals(1);
	seconds->setValue(s.auto_scene_back_ms / 1000.0);
	seconds->setFixedWidth(72);
	seconds->setAlignment(Qt::AlignRight);
	seconds->setKeyboardTracking(false);
	seconds->setAccessibleName(T("Back to Desktop after, seconds"));
	auto *unit = new QLabel(T("s"));
	unit->setObjectName("mrSub");
	delay.controls->addWidget(seconds);
	delay.controls->addWidget(unit);
	timing->add(delay.widget);
	connect(seconds, &QDoubleSpinBox::valueChanged, this, [this](double value) {
		commit([&](Settings &next) { next.auto_scene_back_ms = (int)std::lround(value * 1000); });
	});
	Row black = make_row(T("Fix a black game capture"), T("If the game shows black for 2 s, the capture re-hooks it, once per game"),
			     G_SYNC);
	auto *black_toggle = new ToggleSwitch();
	black_toggle->set_checked_quietly(s.auto_scene_black_fix);
	black_toggle->setAccessibleName(T("Fix a black game capture"));
	black.controls->addWidget(black_toggle);
	timing->add(black.widget);
	connect(black_toggle, &ToggleSwitch::toggled, this,
		[this](bool on) { commit([&](Settings &next) { next.auto_scene_black_fix = on; }); });
	body->addWidget(timing);
	body->addStretch(1);

	// The games list is rebuilt only when it changes; pictures refresh once a second while this page shows.
	auto games_shown = std::make_shared<QString>();
	auto fill_games = [=, this] {
		const Settings &now = plugin->settings();
		QStringList key;
		for (auto &game : plugin->games_seen())
			key << qs(game.exe) + QString::number(game.seen);
		for (auto &rule : now.auto_scene_game_scenes)
			key << qs(rule);
		key << qs(now.auto_scene_game) << qs(now.auto_scene_desktop) << qs(plugin->auto_scene_detail());
		QString joined = key.join('\n');
		if (joined == *games_shown)
			return;
		*games_shown = joined;
		while (games_list->count()) {
			QLayoutItem *item = games_list->takeAt(0);
			if (item->widget())
				item->widget()->deleteLater();
			delete item;
		}
		const auto &seen = plugin->games_seen();
		games_head->setText(QString("%1&nbsp;&nbsp;<span style='font-weight:400;font-size:12px;color:%2'>%3</span>")
					    .arg(T("Games").toHtmlEscaped(), look.muted.name(),
						 seen.empty() ? QString()
						 : seen.size() == 1 ? T("1 seen on this PC")
								    : T("%1 seen on this PC").arg(seen.size())));
		if (seen.empty()) {
			auto *empty = new QLabel(QString("<b>%1</b><br><span style='color:%2;font-size:12px'>%3</span>")
							 .arg(T("No games yet").toHtmlEscaped(), look.muted.name(),
							      T("A game shows up here the first time auto scene switches for it.").toHtmlEscaped()));
			empty->setContentsMargins(16, 14, 16, 14);
			games_list->addWidget(empty);
		}
		QStringList choices;
		for (auto &scene : plugin->scenes_with_capture())
			choices << qs(scene);
		if (!choices.contains(qs(now.auto_scene_game)))
			choices.prepend(qs(now.auto_scene_game));
		const QString keep_desktop = T("Keep Desktop");
		const QString hooked = qs(plugin->auto_scene_detail());
		for (auto &game : seen) {
			QString exe = qs(game.exe), stem = stem_of(exe);
			GameArt art = game_art(exe);
			auto *row = new QWidget();
			row->setObjectName("mrRow");
			auto *line = new QHBoxLayout(row);
			line->setContentsMargins(14, 9, 14, 9);
			line->setSpacing(12);
			auto *picture = new QLabel();
			picture->setFixedSize(96, 45);
			picture->setAlignment(Qt::AlignCenter);
			picture->setStyleSheet(QString("background:%1;border-radius:5px").arg(look.field.name()));
			picture->setPixmap(art.header ? art.picture.scaled(96, 45, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation)
							.copy(0, 0, 96, 45)
						      : art.picture);
			line->addWidget(picture);
			bool front = QFileInfo(exe).fileName().compare(hooked, Qt::CaseInsensitive) == 0;
			auto *texts = new QLabel(QString("<b>%1</b><br><span style='color:%2;font-size:12px'>%3</span>")
							 .arg((art.name.isEmpty() ? qs(plugin->app_name(game.exe)) : art.name).toHtmlEscaped(),
							      look.muted.name(),
							      (QFileInfo(exe).fileName() + ", " + (front ? T("in front now") : seen_text(game.seen)))
								      .toHtmlEscaped()));
			texts->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
			line->addWidget(texts, 1);
			auto *scene_label = new QLabel(T("Scene"));
			scene_label->setStyleSheet(QString("color:%1").arg(look.muted.name()));
			line->addWidget(scene_label);
			auto *combo = new QComboBox();
			combo->addItems(choices);
			combo->addItem(keep_desktop);
			combo->setMinimumWidth(170);
			combo->setAccessibleName(T("Scene for %1").arg(stem));
			QString chosen = qs(now.auto_scene_game);
			for (auto &rule : now.auto_scene_game_scenes) {
				size_t at = rule.find('>');
				if (at != std::string::npos && qs(trim(rule.substr(0, at))).compare(stem, Qt::CaseInsensitive) == 0) {
					QString scene = qs(trim(rule.substr(at + 1)));
					chosen = scene == qs(now.auto_scene_desktop) ? keep_desktop : scene;
				}
			}
			if (combo->findText(chosen) < 0)
				combo->addItem(chosen);
			combo->setCurrentText(chosen);
			line->addWidget(combo);
			connect(combo, &QComboBox::activated, this, [this, combo, stem, keep_desktop] {
				QString picked = combo->currentText();
				commit([&](Settings &next) {
					std::erase_if(next.auto_scene_game_scenes, [&](const std::string &rule) {
						size_t at = rule.find('>');
						return at != std::string::npos && qs(trim(rule.substr(0, at))).compare(stem, Qt::CaseInsensitive) == 0;
					});
					QString scene = picked == keep_desktop ? qs(next.auto_scene_desktop) : picked;
					if (scene != qs(next.auto_scene_game))
						next.auto_scene_game_scenes.push_back((stem + " > " + scene).toStdString());
				});
			});
			if (games_list->count()) {
				auto *rule = new QFrame();
				rule->setObjectName("mrLine");
				rule->setFixedHeight(1);
				games_list->addWidget(rule);
			}
			games_list->addWidget(row);
		}
	};

	auto pictures = [=, this] {
		const Settings &now = plugin->settings();
		bool missing = plugin->auto_scene_state() == AutoSceneState::WaitingSource ||
			       plugin->auto_scene_state() == AutoSceneState::AmbiguousSource;
		QImage game_image = plugin->scene_picture(0, now.auto_scene_game);
		game_side.picture->set(missing ? QImage() : game_image,
				       missing ? T("No Game Capture in this scene") : T("No picture yet"));
		desktop_side.picture->set(plugin->scene_picture(1, now.auto_scene_desktop));
		bar->moments = plugin->scene_changes();
		bar->update();
	};
	auto *ticker = new QTimer(page);
	ticker->setInterval(1000);
	connect(ticker, &QTimer::timeout, this, [this, pictures] {
		if (on_page(AutoScene) && isVisible())
			pictures();
	});
	ticker->start();

	refreshers.push_back([=, this] {
		if (!on_page(AutoScene))
			return;
		Look look = look_of(this);
		const Settings &now = plugin->settings();
		AutoSceneState state = plugin->auto_scene_state();
		QString detail = qs(plugin->auto_scene_detail());
		toggle->set_checked_quietly(now.auto_scene_enabled);
		paused_note->setVisible(state == AutoSceneState::OtherObs);
		scenes->setEnabled(now.auto_scene_enabled);
		hour->setVisible(now.auto_scene_enabled || !plugin->scene_changes().empty());

		const QString current_scene = [&] {
			obs_source_t *source = obs_frontend_get_current_scene();
			QString name = source ? qs(obs_source_get_name(source)) : QString();
			obs_source_release(source);
			return name;
		}();
		bool missing = state == AutoSceneState::WaitingSource || state == AutoSceneState::AmbiguousSource;
		bool game_air = current_scene == qs(now.auto_scene_game) ||
				(current_scene != qs(now.auto_scene_desktop) &&
				 std::any_of(now.auto_scene_game_scenes.begin(), now.auto_scene_game_scenes.end(),
					     [&](auto &rule) { return qs(rule).section('>', 1).trimmed() == current_scene; }));
		bool desktop_air = current_scene == qs(now.auto_scene_desktop);
		auto air = [&](const Side &side, bool on, bool warn, const QString &idle) {
			side.frame->setProperty("air", on && !warn);
			side.frame->setProperty("warn", warn);
			side.frame->style()->unpolish(side.frame);
			side.frame->style()->polish(side.frame);
			side.state->setText(warn ? QString("<span style='color:%1'>%2</span>").arg(look.warn.name(), T("No capture"))
					    : on ? QString("<span style='color:%1'>&#9679;&nbsp;%2</span>").arg(look.ok.name(), T("On air"))
						 : QString("<span style='color:%1'>%2</span>").arg(look.faint.name(), idle));
		};
		air(game_side, game_air, missing && now.auto_scene_enabled, T("Waiting"));
		air(desktop_side, desktop_air, false, T("Waiting"));
		bool game_warn = missing && now.auto_scene_enabled;
		air_frame->follow(game_air && !game_warn ? game_side.frame : desktop_air ? desktop_side.frame : nullptr);
		game_side.picture->set_idle(!game_air);
		desktop_side.picture->set_idle(!desktop_air);
		capture->set(missing ? T("Choose source") : qs(now.auto_scene_game_source));

		QString line;
		QColor dot = look.faint;
		switch (state) {
		case AutoSceneState::Off:
			line = now.auto_scene_enabled ? T("Starting...") : T("Off. Scenes change only when you switch them.");
			break;
		case AutoSceneState::WaitingScenes:
			line = T("Scenes \"%1\" and \"%2\" must both exist").arg(qs(now.auto_scene_game), qs(now.auto_scene_desktop));
			dot = look.warn;
			break;
		case AutoSceneState::OtherObs:
			line = T("Another OBS is running, so its game hook is left alone");
			dot = look.warn;
			break;
		case AutoSceneState::Checking:
			line = T("Starting...");
			break;
		case AutoSceneState::WaitingSource:
			line = T("%1 was renamed or removed, so it stays on Desktop").arg(qs(now.auto_scene_game_source));
			dot = look.warn;
			break;
		case AutoSceneState::AmbiguousSource:
			line = T("Several game captures in \"%1\". Choose the one to use.").arg(qs(now.auto_scene_game));
			dot = look.warn;
			break;
		default:
			dot = look.ok;
			line = detail.isEmpty() ? T("Waiting for a game in front")
			       : detail == "*"  ? T("%1 is capturing a game").arg(qs(now.auto_scene_game_source))
						: T("%1 is in front, %2 has hooked it").arg(detail, qs(now.auto_scene_game_source));
		}
		if (plugin->paused_by_script())
			line = T("Paused while the old script is loaded"), dot = look.warn;
		status->setText(QString("<span style='color:%1'>&#9679;</span>&nbsp;&nbsp;%2").arg(dot.name(), line.toHtmlEscaped()));

		// last hour legend
		double now_s = (double)QDateTime::currentSecsSinceEpoch(), start = now_s - 3600, game_s = 0, desktop_s = 0;
		const auto &moments = plugin->scene_changes();
		int switches = 0;
		for (size_t i = 0; i < moments.size(); i++) {
			double from = std::max(moments[i].at, start), to = i + 1 < moments.size() ? moments[i + 1].at : now_s;
			if (to <= start)
				continue;
			if (moments[i].kind == 1)
				game_s += to - from;
			else if (moments[i].kind == 0)
				desktop_s += to - from;
			if (i > 0 && moments[i].at >= start)
				switches++;
		}
		auto swatch = [](const char *color) { return QString("<span style='color:%1'>&#9632;</span>&nbsp;").arg(color); };
		legend->setText(swatch("#3D63DD") + T("Game %1 min").arg(std::lround(game_s / 60)) + "&nbsp;&nbsp;&nbsp;" + swatch("#4A4F5C") +
				T("Desktop %1 min").arg(std::lround(desktop_s / 60)) + "&nbsp;&nbsp;&nbsp;" +
				(switches == 1 ? T("1 switch") : T("%1 switches").arg(switches)));

		QStringList names;
		for (auto &name : now.app_other_names)
			names << QString("<span style='background:%1;color:%2'>&nbsp;%3&nbsp;</span>")
					 .arg(look.card_line.name(), look.text2.name(), qs(name).toHtmlEscaped());
		chips->setText(names.isEmpty() ? QString("<span style='color:%1'>%2</span>").arg(look.muted.name(), T("No apps yet"))
					       : names.join("&nbsp; "));
		{
			QSignalBlocker block(seconds);
			if (!seconds->hasFocus())
				seconds->setValue(now.auto_scene_back_ms / 1000.0);
		}
		black_toggle->set_checked_quietly(now.auto_scene_black_fix);
		fill_games();
		pictures();
	});
	return page;
}

} // namespace mr
