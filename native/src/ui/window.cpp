// The window's frame: the pages column, the language list, "All changes saved", the page stack, and the test hooks.
// The pages themselves are in page_*.cpp.
#include "window.h"
#include "kit.h"
#include "parts.h"
#include "texts.h"
#include "obs/plugin.h"

#include <QDir>
#include <QFontMetrics>
#include <QScrollBar>
#include <QRegularExpression>
#include <QEventLoop>
#include <QScrollArea>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace mr {
namespace {

// The language button at the foot of the pages column: flag, own name, a divider and a chevron.
class LanguageButton : public QAbstractButton {
public:
	LanguageButton(const QPixmap &flag, const QString &name) : flag(flag)
	{
		setText(name);
		setFixedHeight(32);
		setCursor(Qt::PointingHandCursor);
		setFocusPolicy(Qt::TabFocus);
		setAccessibleName(T("Interface language"));
	}
	bool open = false;

protected:
	void enterEvent(QEnterEvent *) override
	{
		hover = true;
		update();
	}
	void leaveEvent(QEvent *) override
	{
		hover = false;
		update();
	}
	void paintEvent(QPaintEvent *) override
	{
		Look look = look_of(this);
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(Qt::NoPen);
		painter.setBrush(hover || open ? look.control_hover : look.control);
		painter.drawRoundedRect(QRectF(rect()), 4, 4);
		painter.drawPixmap(QRect(10, (height() - 10) / 2, 20, 10), flag);
		painter.setFont(text_font(13));
		painter.setPen(look.dark ? QColor(Qt::white) : look.text);
		painter.drawText(QRectF(40, 0, width() - 76, height()), Qt::AlignVCenter | Qt::AlignLeft, text());
		painter.fillRect(QRectF(width() - 28, 0, 1, height()), look.side_line.lighter(115));
		painter.setFont(icon_font(10));
		painter.setPen(look.text2);
		painter.drawText(QRectF(width() - 28, 0, 28, height()), Qt::AlignCenter, QString(QChar(open ? G_UP : G_DOWN)));
		if (shows_focus(this)) {
			painter.setPen(QPen(look.accent_light, 2));
			painter.setBrush(Qt::NoBrush);
			painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 4, 4);
		}
	}

private:
	QPixmap flag;
	bool hover = false;
};

} // namespace

SettingsWindow::SettingsWindow(Plugin *plugin_, QWidget *parent) : QDialog(parent), plugin(plugin_)
{
	setObjectName("mrWindow");
	setWindowTitle("Moment Replays");
	setWindowFlag(Qt::WindowContextHelpButtonHint, false);
	resize(901, 820); // 760 for the pages, as before the title band
	setMinimumSize(860, 620);
	build();
	connect(plugin, &Plugin::state_changed, this, [this] { refresh(); });
	auto *clock = new QTimer(this); // "2 min ago" and the live states
	connect(clock, &QTimer::timeout, this, [this] { refresh(); });
	clock->start(2000);
}

void SettingsWindow::commit(const std::function<void(Settings &)> &change, bool explicitly_pick_capture)
{
	if (building)
		return;
	Settings next = plugin->settings();
	std::string language = next.interface_language;
	change(next);
	if (next == plugin->settings())
		return;
	if (plugin->set_settings(next, explicitly_pick_capture)) {
		QMessageBox::warning(this, "Moment Replays", T("This entry can't be used. Names can't contain < > / \\ | * ? : \" %"));
		QTimer::singleShot(0, this, [this] { build(); }); // back to what is saved
		return;
	}
	saved();
	if (plugin->settings().interface_language != language && !rebuild_queued) {
		rebuild_queued = true; // not from inside the control's own signal
		QTimer::singleShot(0, this, [this] {
			rebuild_queued = false;
			build();
		});
	}
}

void SettingsWindow::saved()
{
	if (pill && !building)
		pill->pulse();
}

bool SettingsWindow::on_page(Page page) const
{
	return pages && pages->currentIndex() == page;
}

void SettingsWindow::refresh()
{
	if (building)
		return;
	for (auto &update : refreshers)
		update();
}

void SettingsWindow::show_page(int index)
{
	if (index < 0 || index >= PageCount)
		return;
	current_page = index;
	nav->set_current(index, true);
	pages->show_page(index, true);
	refresh();
}

KeyField *SettingsWindow::key_field(const std::string &name)
{
	auto *field = new KeyField([this, name] { return plugin->hotkey_text(name); },
				   [this, name](const json &bindings) {
					   plugin->set_hotkey_bindings(name, bindings);
					   saved();
				   });
	field->setProperty("hotkey", qs(name));
	return field;
}

QWidget *SettingsWindow::sidebar()
{
	Look look = look_of(this);
	auto *side = new QFrame();
	side->setObjectName("mrSide");
	side->setFixedWidth(168);
	auto *box = new QVBoxLayout(side);
	box->setContentsMargins(8, 12, 8, 10);
	box->setSpacing(0);

	nav = new NavList();
	const std::pair<ushort, const char *> entries[] = {{G_HOME, "Overview"}, {G_SAVE, "Saving"},  {G_NAMING, "Naming"},
							   {G_MONITOR, "Auto scene"}, {G_SOUND, "Sounds"}, {G_SETTINGS, "General"}};
	for (auto &[glyph, title] : entries)
		nav->add(glyph, T(title));
	connect(nav, &NavList::picked, this, [this](int index) {
		current_page = index;
		pages->show_page(index, true);
		refresh();
	});
	box->addWidget(nav);
	box->addStretch(1);

	pill = new SavedPill();
	pill->setProperty("label", T("All changes saved"));
	pill->setContentsMargins(0, 0, 0, 0);
	auto *pill_line = new QHBoxLayout();
	pill_line->setContentsMargins(6, 0, 6, 6);
	pill_line->addWidget(pill);
	box->addLayout(pill_line);

	const std::string code_now = plugin->settings().interface_language;
	auto flag_of = [this](const std::string &code) {
		return QPixmap(qs(path_u8(plugin->env().data_dir / "flags" / (code + ".png"))));
	};
	QString name_now = qs(code_now);
	for (auto &[code, name] : languages())
		if (code == code_now)
			name_now = qs(name);
	auto *language = new LanguageButton(flag_of(code_now), name_now);
	language->setObjectName("mrLanguage");
	box->addWidget(language);
	pick_language = [this](const std::string &code) {
		for (auto &entry : languages())
			if (entry.first == code) {
				commit([&](Settings &s) { s.interface_language = code; });
				return true;
			}
		return false;
	};
	connect(language, &QAbstractButton::clicked, this, [this, language, flag_of, code_now] {
		auto *popup = new Popup(language, true);
		for (auto &[code, name] : languages()) {
			auto *item = new MenuItem(qs(name));
			item->picture = flag_of(code);
			item->current = code == code_now;
			popup->box->addWidget(item);
			connect(item, &QAbstractButton::clicked, this, [this, popup, code = code] {
				popup->close_animated();
				QTimer::singleShot(110, this, [this, code] { pick_language(code); });
			});
		}
		language->open = true;
		language->update();
		QPointer<LanguageButton> guard(language);
		popup->closed = [guard] {
			if (guard) {
				guard->open = false;
				guard->update();
			}
		};
		popup->open();
	});

	auto *version = new QWidget();
	auto *version_line = new QHBoxLayout(version);
	version_line->setContentsMargins(6, 8, 6, 2);
	version_line->setSpacing(6);
	auto *ours = new QLabel(T("Version %1").arg(VERSION));
	auto *obs = new QLabel(QString("OBS %1").arg(obs_get_version_string()));
	ours->setStyleSheet(QString("color:%1;font-size:12px").arg(look.muted.name()));
	obs->setStyleSheet(QString("color:%1;font-size:12px").arg(mix(look.side, look.muted, 0.5).name()));
	version_line->addWidget(ours);
	version_line->addStretch(1);
	version_line->addWidget(obs);
	box->addWidget(version);

	auto *by = new QLabel(QString("<a href='https://github.com/Arkanoidvfx' style='text-decoration:none;color:%1'>by "
				      "<b style='color:%2'>ArkanoidVFX</b>&nbsp;<span style=\"font-family:'Segoe Fluent Icons','Segoe MDL2 "
				      "Assets';font-size:10px\">%3</span></a>")
				      .arg(look.muted.name(), look.text2.name(), QString(QChar(G_EXTERNAL))));
	by->setStyleSheet("font-size:12px");
	by->setContentsMargins(6, 1, 6, 0);
	by->setCursor(Qt::PointingHandCursor);
	by->setToolTip(T("ArkanoidVFX on GitHub"));
	connect(by, &QLabel::linkActivated, this, [](const QString &url) {
		if (!test_mode())
			QDesktopServices::openUrl(QUrl(url));
	});
	box->addWidget(by);
	return side;
}

void SettingsWindow::build()
{
	building = true;
	refreshers.clear();
	motion_demos.clear();
	if (layout()) {
		QLayoutItem *item;
		while ((item = layout()->takeAt(0))) {
			if (item->widget())
				item->widget()->deleteLater();
			delete item;
		}
		delete layout();
	}
	Look l = look_of(this);
	auto c = [](const QColor &color) { return color.name(); };
	setStyleSheet(QString(R"(
		#mrWindow, #mrWindow QWidget { font-family: 'Segoe UI Variable Text', 'Segoe UI'; font-size: 13px; }
		#mrWindow, #mrPage, #mrScroll, #mrScroll > QWidget > QWidget { background: %1; }
		#mrSide { background: %2; border: none; border-right: 1px solid %3; }
		#mrHeader { background: %2; border: none; border-bottom: 1px solid %3; }
		QLabel#mrBrand { font-family: 'Segoe UI Variable Display', 'Segoe UI'; font-size: 26px; font-weight: 700; color: %8; }
		QFrame#mrCard { background: %4; border: 1px solid %5; border-radius: 6px; }
		QFrame#mrCard[warn="true"] { border-color: %13; }
		QFrame#mrLine { background: %6; border: none; }
		QWidget#mrRow[warn="true"] { background: %14; }
		QLabel#mrTitle { font-family: 'Segoe UI Variable Display', 'Segoe UI'; font-size: 20px; font-weight: 600; color: %8; }
		QLabel#mrHeading { font-weight: 600; color: %9; }
		QLabel#mrRowTitle { font-weight: 600; color: %8; }
		QLabel#mrSub { color: %10; font-size: 12px; }
		QLabel#mrTag { background: %5; color: %9; font-size: 11px; padding: 1px 6px; border-radius: 3px; }
		QLabel#mrTag[player="true"] { background: %17; color: %18; }
		QLineEdit, QSpinBox { background: %11; border: 1px solid %12; border-radius: 4px; padding: 0 8px; min-height: 26px;
			color: %8; selection-background-color: %7; }
		QLineEdit:focus, QSpinBox:focus { border-color: %15; }
		QLineEdit[mono="true"] { font-family: 'Cascadia Mono', Consolas; font-size: 12px; }
		QComboBox { background: %16; border: none; border-radius: 4px; padding: 0 10px; min-height: 28px; color: %8; }
		QComboBox:editable { background: %11; border: 1px solid %12; }
		QComboBox QAbstractItemView { background: %4; border: 1px solid %5; selection-background-color: %16; color: %8; }
		QSlider { min-height: 18px; }
		QSlider::groove:horizontal { height: 4px; background: %16; border-radius: 2px; }
		QSlider::sub-page:horizontal { background: %15; border-radius: 2px; }
		QSlider::handle:horizontal { background: white; width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; }
		QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }
		QScrollBar::handle:vertical { background: %16; border-radius: 3px; min-height: 32px; margin: 2px; }
		QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page { height: 0; background: none; }
		#mrPopup { background: %4; border: 1px solid %5; border-radius: 6px; }
		QFrame#mrScene { background: %1; border: 1px solid %5; border-radius: 6px; }
		QFrame#mrScene[warn="true"] { border: 2px solid %13; }
		QDoubleSpinBox { background: %11; border: 1px solid %12; border-radius: 4px; padding: 0 8px; min-height: 26px; color: %8; }
		QToolTip { background: %4; color: %8; border: 1px solid %5; padding: 4px 6px; }
	)")
			      .arg(c(l.window), c(l.side), c(l.side_line), c(l.card), c(l.card_line), c(l.row_line), c(l.accent),
				   c(l.dark ? QColor(Qt::white) : l.text), c(l.text2), c(l.muted), c(l.field), c(l.field_line),
				   c(mix(l.card_line, l.warn, 0.45)), c(l.warn_row), c(l.accent_light))
			      .arg(c(l.control), c(mix(l.card, l.accent, 0.22)), c(mix(l.accent_light, Qt::white, 0.3))));

	set_player_logo(":/moment-replays/Moment_Player_Logo.png");
	auto *frame = new QVBoxLayout(this);
	frame->setContentsMargins(0, 0, 0, 0);
	frame->setSpacing(0);
	// The product's name across the top, in the sidebar's colour: the two read as one frame around the pages.
	auto *header = new QFrame();
	header->setObjectName("mrHeader");
	header->setFixedHeight(64);
	auto *header_line = new QHBoxLayout(header);
	header_line->setContentsMargins(18, 0, 18, 1);
	auto *brand = new QLabel("Moment Replays");
	brand->setObjectName("mrBrand");
	header_line->addWidget(brand, 0, Qt::AlignVCenter);
	header_line->addStretch(1);
	frame->addWidget(header);
	auto *below = new QWidget(); // a widget, not a layout: a rebuild deletes the old sidebar and pages with it
	auto *root = new QHBoxLayout(below);
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(0);
	frame->addWidget(below, 1);
	root->addWidget(sidebar());
	pages = new PageStack();
	pages->addWidget(page_overview());
	pages->addWidget(page_saving());
	pages->addWidget(page_naming());
	pages->addWidget(page_autoscene());
	pages->addWidget(page_sounds());
	pages->addWidget(page_general());
	root->addWidget(pages, 1);
	nav->set_current(current_page, false);
	pages->show_page(current_page, false);
	building = false;
	refresh();
}

void SettingsWindow::save_shots(const QString &folder)
{
	const char *names[] = {"1-overview", "2-saving", "3-naming", "4-autoscene", "5-sounds", "6-general"};
	QDir(folder).mkpath("full");
	for (int i = 0; i < PageCount; i++) {
		current_page = i;
		nav->set_current(i, false);
		pages->show_page(i, false);
		refresh();
		for (int k = 0; k < 3; k++)
			QCoreApplication::processEvents();
		grab().save(QString("%1/%2.png").arg(folder, names[i]));
		auto *scroll = qobject_cast<QScrollArea *>(pages->widget(i));
		if (!scroll)
			scroll = pages->widget(i)->findChild<QScrollArea *>();
		if (scroll) // the whole page, past the window's bottom
			scroll->widget()->grab().save(QString("%1/full/%2.png").arg(folder, names[i]));
	}
	for (const MotionDemo &demo : motion_demos) {
		current_page = demo.page;
		nav->set_current(demo.page, false);
		pages->show_page(demo.page, false);
		refresh();
		QCoreApplication::processEvents();
		demo.start();
		QEventLoop wait;
		QTimer::singleShot(demo.at_ms, &wait, &QEventLoop::quit);
		wait.exec();
		grab().save(QString("%1/motion-%2.png").arg(folder, demo.name));
		QTimer::singleShot(500, &wait, &QEventLoop::quit);
		wait.exec();
		refresh(); // the real state back
	}
	auto *language = findChild<QAbstractButton *>("mrLanguage");
	language->click();
	QCoreApplication::processEvents();
	if (auto *popup = findChild<Popup *>()) {
		popup->setWindowOpacity(1);
		popup->grab().save(folder + "/languages.png");
		popup->close();
	}
}

// Every page in turn: labels whose text is cut off, sidebar names and the saved line that run past their space, and
// pages wider than the window (a row that cannot shrink pushes the whole page sideways).
QStringList SettingsWindow::misfits()
{
	QStringList found;
	auto plain = [](QString text) {
		return text.remove(QRegularExpression("<[^>]*>")).replace("&nbsp;", " ").replace('\n', ' ');
	};
	auto said = [&](QWidget *w) {
		if (auto *label = qobject_cast<QLabel *>(w))
			return plain(label->text()).left(60);
		if (auto *button = qobject_cast<QAbstractButton *>(w))
			return button->text().left(60);
		return QString(w->metaObject()->className());
	};
	QFontMetrics nav_font(text_font(13));
	for (int i = 0; i < nav->count(); i++)
		if (nav_font.horizontalAdvance(nav->button(i)->text()) > nav->button(i)->width() - 40)
			found << "sidebar \"" + nav->button(i)->text() + "\"";
	if (!pill->fits())
		found << QString("saved line \"%1\" (%2 px)").arg(pill->property("label").toString()).arg(pill->width());
	for (int i = 0; i < PageCount; i++) {
		current_page = i;
		nav->set_current(i, false);
		pages->show_page(i, false);
		refresh();
		for (int k = 0; k < 3; k++)
			QCoreApplication::processEvents();
		auto *scroll = qobject_cast<QScrollArea *>(pages->widget(i));
		if (scroll && scroll->horizontalScrollBar()->maximum() > 0) {
			// name what sticks out: the innermost widgets that end past the window's edge
			QWidget *inner = scroll->widget();
			int edge = scroll->viewport()->width();
			QStringList culprits;
			for (QWidget *w : inner->findChildren<QWidget *>()) {
				if (!w->isVisible() || w->mapTo(inner, QPoint(w->width(), 0)).x() <= edge)
					continue;
				bool inner_most = true;
				for (QWidget *child : w->findChildren<QWidget *>())
					if (child->isVisible() && child->mapTo(inner, QPoint(child->width(), 0)).x() > edge)
						inner_most = false;
				if (inner_most && culprits.size() < 3)
					culprits << said(w);
			}
			found << QString("page %1 is %2 px too wide (%3)").arg(i + 1).arg(scroll->horizontalScrollBar()->maximum()).arg(culprits.join(", "));
		}
		for (QLabel *label : pages->widget(i)->findChildren<QLabel *>()) {
			if (!label->isVisible() || label->wordWrap() || label->text().isEmpty() || label->width() <= 0)
				continue;
			if (label->sizeHint().width() > label->width() + 2)
				found << QString("page %1 \"%2\"").arg(i + 1).arg(plain(label->text()));
		}
		for (QWidget *w : pages->widget(i)->findChildren<QWidget *>()) // no Q_OBJECT: findChildren<InlineKeys *> takes any widget
			if (auto *line = dynamic_cast<InlineKeys *>(w); line && line->isVisible() && !line->fits())
				found << QString("page %1 key line cut off (%2x%3 px)").arg(i + 1).arg(line->width()).arg(line->height());
	}
	found.removeDuplicates();
	return found;
}

// Operates every kind of control the way a user would and puts each one back. The settings must come out as they
// went in. Buttons that open file dialogs are left alone.
std::string SettingsWindow::self_test()
{
	auto pump = [] {
		for (int i = 0; i < 3; i++)
			QCoreApplication::processEvents();
	};
	json before = plugin->settings().to_json();
	int toggles = 0, sliders = 0, choices = 0, keys = 0, pages_seen = 0;
	for (int page = 0; page < PageCount; page++) {
		nav->button(page)->click();
		pump();
		pages_seen += pages->currentIndex() == page;
	}
	for (auto *toggle : findChildren<ToggleSwitch *>()) {
		if (toggle->property("selfTest").toString() == "skip")
			continue;
		toggle->click();
		pump();
		toggle->click();
		pump();
		toggles++;
	}
	for (auto *slider : findChildren<QSlider *>()) {
		int value = slider->value();
		slider->setValue(value == slider->maximum() ? value - 1 : value + 1);
		pump();
		slider->setValue(value);
		pump();
		sliders++;
	}
	for (auto *choice : findChildren<Segmented *>()) {
		int was = choice->current();
		for (int i = 0; i < choice->count(); i++) {
			choice->click(i);
			pump();
		}
		choice->click(was);
		pump();
		choices++;
	}

	bool template_ok = true;
	for (auto *edit : findChildren<QLineEdit *>()) {
		if (edit->text().toStdString() != plugin->settings().clips_filename_template)
			continue;
		QString original = edit->text();
		edit->setText("%NAME_%Q"); // not a valid template: must not be saved
		pump();
		template_ok = plugin->settings().clips_filename_template == original.toStdString();
		edit->setText("%NAME_%H-%M");
		pump();
		template_ok = template_ok && plugin->settings().clips_filename_template == "%NAME_%H-%M";
		edit->setText(original);
		pump();
		break;
	}

	bool keys_ok = true;
	for (auto *field : findChildren<KeyField *>()) {
		std::string name = field->property("hotkey").toString().toStdString();
		if (name.empty())
			continue; // OBS's own keys
		json old = plugin->hotkey_bindings(name);
		QMouseEvent click(QEvent::MouseButtonPress, QPointF(5, 5), QPointF(5, 5), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
		QCoreApplication::sendEvent(field, &click);
		QKeyEvent press(QEvent::KeyPress, Qt::Key_F24, Qt::ControlModifier, 0, 0x87 /* VK_F24 */, 0);
		QCoreApplication::sendEvent(field, &press);
		pump();
		keys_ok = keys_ok && plugin->hotkey_text(name) == "Ctrl + F24";
		plugin->set_hotkey_bindings(name, old);
		pump();
		keys++;
	}

	const std::string language = plugin->settings().interface_language;
	QStringList misfit;
	auto select_language = [&](const std::string &code) {
		if (!pick_language(code))
			return false;
		pump();
		QCoreApplication::processEvents();
		for (const QString &text : misfits())
			misfit << qs(code) + ": " + text;
		return nav->button(0)->text() == T("Overview") && (code == "en" || T("Interface language") != "Interface language") &&
		       load_settings({plugin->settings_path()}, plugin->env()).interface_language == code;
	};
	bool rebuilt = true;
	for (const auto &entry : languages())
		rebuilt &= select_language(entry.first);
	rebuilt &= select_language(language);

	bool unchanged = plugin->settings().to_json() == before;
	misfit.removeDuplicates();
	return std::format("pages {}, toggles {}, sliders {}, choices {}, keys {} ({}), file name {}, language switch {}, "
			   "settings unchanged: {}, texts fit: {}",
			   pages_seen, toggles, sliders, choices, keys, keys_ok ? "ok" : "WRONG", template_ok ? "ok" : "WRONG",
			   rebuilt ? "ok" : "WRONG", unchanged ? "yes" : "NO",
			   misfit.isEmpty() ? std::string("yes") : "NO | " + misfit.join(" | ").toStdString());
}

} // namespace mr
