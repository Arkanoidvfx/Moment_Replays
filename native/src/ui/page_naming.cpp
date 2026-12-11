// Naming: what a clip is named after, the file name pattern with a live example, and the game names list.
#include "window.h"
#include "kit.h"
#include "parts.h"
#include "texts.h"
#include "obs/plugin.h"
#include "core/naming.h"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QTimer>
#include <QVBoxLayout>

namespace mr {
namespace {

std::pair<QString, QString> split_rule(const std::string &rule)
{
	size_t at = rule.find('>');
	return {qs(trim(rule.substr(0, at))), qs(at == std::string::npos ? "" : trim(rule.substr(at + 1)))};
}

bool is_path(const QString &text)
{
	return text.contains('\\') || text.contains('/') || text.contains(':');
}

} // namespace

QWidget *SettingsWindow::page_naming()
{
	Look look = look_of(this);
	QVBoxLayout *body;
	QWidget *page = page_of(T("Naming"), body);
	const Settings &s = plugin->settings();

	auto *top = new Card();
	Row after = make_row(T("Name clips after"), {}, G_NAMING);
	auto *mode = new Segmented({T("App at save"), T("Most active app"), T("Scene")});
	mode->set_current(std::clamp(s.clips_naming_mode, 0, 2), false);
	after.controls->addWidget(mode);
	connect(mode, &Segmented::picked, this, [this](int index) {
		commit([&](Settings &next) { next.clips_naming_mode = index; });
		refresh();
	});
	top->add(after.widget);

	Row name = make_row(T("File name"), T("Type it, or click a part to add it where the cursor is"), G_EDIT);
	auto *field_line = new QHBoxLayout();
	field_line->setContentsMargins(0, 8, 0, 0);
	field_line->setSpacing(8);
	auto *tmpl = new QLineEdit(qs(s.clips_filename_template));
	tmpl->setProperty("mono", true);
	tmpl->setAccessibleName(T("File name"));
	tmpl->setToolTip(T("%NAME: clip name. %d day, %m month, %Y year, %y short year, %H hour, %I 12-hour, %p AM/PM, %M minute, "
			   "%S second, %f microsecond, %a %A weekday, %b %B month name, %j day of the year, %U %W week. %z and %Z produce no text."));
	auto *presets = new Button(T("Presets"), G_DOWN);
	field_line->addWidget(tmpl, 1);
	field_line->addWidget(presets);
	name.texts->addLayout(field_line);
	auto *preview = new QLabel();
	preview->setContentsMargins(0, 4, 0, 0);
	name.texts->addWidget(preview);
	auto *chips = new FlowLayout(6);
	chips->setContentsMargins(0, 4, 0, 2);
	const std::pair<const char *, const char *> parts[] = {{"%NAME", "game"}, {"%d", "day"},     {"%m", "month"}, {"%Y", "year"},
								{"%H", "hour"},   {"%M", "minute"}, {"%S", "second"}};
	for (auto &[code, label] : parts) {
		auto *chip = new Button(QString("%1  %2").arg(code, T(label)));
		chip->setAccessibleName(T(label));
		chips->addWidget(chip);
		connect(chip, &QAbstractButton::clicked, this, [tmpl, code] {
			tmpl->insert(code);
			tmpl->setFocus();
		});
	}
	name.texts->addLayout(chips);
	top->add(name.widget);
	body->addWidget(top);

	auto show_preview = [=] {
		try {
			preview->setText(QString("<span style=\"font-family:'Segoe Fluent Icons','Segoe MDL2 Assets';font-size:11px\">%1</span>&nbsp; "
						 "<span style=\"font-family:'Cascadia Mono',Consolas;font-size:12px\">%2</span>")
						 .arg(QString(QChar(G_OK)), (qs(gen_filename_now("Deadlock", tmpl->text().toStdString())) + ".mp4").toHtmlEscaped()));
			preview->setStyleSheet(QString("color:%1").arg(look.ok.name()));
			return true;
		} catch (const FilenameError &error) {
			preview->setText(error.kind == FilenameError::Format ? T("Invalid file name format.")
									      : T("A file name can't contain / \\ : \" < > * ? | %"));
			preview->setStyleSheet(QString("color:%1;font-size:12px").arg(look.bad.name()));
			return false;
		}
	};
	connect(tmpl, &QLineEdit::textChanged, this, [this, tmpl, show_preview] {
		if (show_preview()) // a pattern that can't make a name is never saved
			commit([&](Settings &next) { next.clips_filename_template = tmpl->text().toStdString(); });
		else
			shake(tmpl);
	});
	show_preview();
	connect(presets, &QAbstractButton::clicked, this, [this, presets, tmpl] {
		auto *popup = new Popup(presets);
		for (const char *pattern : {"%NAME_%d.%m.%Y_%H-%M-%S", "%NAME %Y-%m-%d %H-%M-%S", "%Y-%m-%d_%H-%M-%S_%NAME", "%NAME_%H-%M-%S"}) {
			auto *item = new MenuItem(qs(gen_filename_now("Deadlock", pattern)) + ".mp4", pattern);
			item->current = tmpl->text() == pattern;
			popup->box->addWidget(item);
			connect(item, &QAbstractButton::clicked, this, [popup, tmpl, pattern] {
				tmpl->setText(pattern);
				popup->close_animated();
			});
		}
		popup->open();
	});

	// ---- game names
	body->addSpacing(10);
	body->addWidget(page_heading(T("Game names")));
	auto *names = new Card();
	auto *head = new QWidget();
	auto *head_line = new QHBoxLayout(head);
	head_line->setContentsMargins(14, 10, 12, 10);
	head_line->setSpacing(8);
	auto *head_text = new QLabel(T("Clip names use these instead of the program name"));
	head_text->setObjectName("mrSub");
	head_text->setWordWrap(true); // the buttons keep their size; the line wraps in long languages
	head_text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	head_line->addWidget(head_text, 1);
	auto *add_recent = new Button(T("Add from recent apps"), G_ADD, Button::Primary);
	auto *add = new Button(T("Add"));
	auto *more = new Button({}, G_MORE, Button::Icon);
	more->setToolTip(T("Import or export"));
	more->setAccessibleName(T("Import or export"));
	head_line->addWidget(add_recent);
	head_line->addWidget(add);
	head_line->addWidget(more);
	names->add(head);

	auto *columns = new QWidget();
	auto *columns_line = new QHBoxLayout(columns);
	columns_line->setContentsMargins(52, 6, 54, 6);
	auto *left_title = new QLabel(T("Program or folder"));
	auto *right_title = new QLabel(T("Clip name"));
	for (QLabel *label : {left_title, right_title})
		label->setStyleSheet(QString("font-size:12px;font-weight:600;color:%1").arg(look.muted.name()));
	right_title->setFixedWidth(150);
	columns_line->addWidget(left_title, 1);
	columns_line->addWidget(right_title);
	names->add(columns);

	auto *rows_holder = new QWidget();
	auto *rows_box = new QVBoxLayout(rows_holder);
	rows_box->setContentsMargins(0, 0, 0, 0);
	rows_box->setSpacing(0);
	names->add(rows_holder);
	auto *foot = hint_label(T("A full path or folder wins over a program name."));
	foot->setContentsMargins(14, 10, 14, 10);
	names->add(foot);
	body->addWidget(names);
	body->addStretch(1);

	// The list is the settings' two lists: a row with a path is a path name, any other an .exe name fix.
	struct Line {
		QLineEdit *left, *right;
	};
	auto lines = std::make_shared<std::vector<Line>>();
	auto store = [this, lines] {
		std::vector<std::string> aliases, fixes;
		for (auto &line : *lines) {
			QString left = line.left->text().trimmed(), right = line.right->text().trimmed();
			if (left.isEmpty() && right.isEmpty())
				continue;
			(is_path(left) ? aliases : fixes).push_back((left + " > " + right).toStdString());
		}
		commit([&](Settings &next) {
			next.aliases_list = aliases;
			next.app_name_replacements = fixes;
		});
	};
	auto add_line = std::make_shared<std::function<void(const QString &, const QString &, bool)>>();
	*add_line = [this, rows_box, lines, store, look, add_line](const QString &left, const QString &right, bool focus) {
		auto *row = new QWidget();
		auto *line = new QHBoxLayout(row);
		line->setContentsMargins(14, 7, 14, 7);
		line->setSpacing(10);
		auto *badge = new QLabel(QString(QChar(is_path(left) ? G_FOLDER : G_GAME)));
		badge->setFixedSize(26, 26);
		badge->setAlignment(Qt::AlignCenter);
		badge->setStyleSheet(glyph_style(look.text2, 13) + QString(";background:%1;border-radius:5px").arg(look.card_line.name()));
		auto *program = new QLineEdit(left);
		program->setProperty("mono", true);
		program->setFrame(false);
		program->setStyleSheet(QString("QLineEdit{background:transparent;border:1px solid transparent;font-weight:600}"
					       "QLineEdit:focus{background:%1;border-color:%2}")
					       .arg(look.field.name(), look.accent_light.name()));
		program->setPlaceholderText(T("program.exe or a folder"));
		program->setAccessibleName(T("Program or folder"));
		auto *arrow = glyph_label(G_ARROW_RIGHT, look.text2, 14);
		auto *clip = new QLineEdit(right);
		clip->setFixedWidth(150);
		clip->setAccessibleName(T("Clip name"));
		auto *remove = new Button({}, G_DELETE, Button::Icon);
		remove->setToolTip(T("Remove"));
		remove->setAccessibleName(T("Remove"));
		line->addWidget(badge);
		line->addWidget(program, 1);
		line->addWidget(arrow);
		line->addWidget(clip);
		line->addWidget(remove);
		if (rows_box->count()) {
			auto *rule = new QFrame();
			rule->setObjectName("mrLine");
			rule->setFixedHeight(1);
			rows_box->addWidget(rule);
		}
		rows_box->addWidget(row);
		lines->push_back({program, clip});
		connect(program, &QLineEdit::editingFinished, this, [store, badge, program, look] {
			set_glyph(badge, is_path(program->text()) ? G_FOLDER : G_GAME, look.text2, 13);
			badge->setStyleSheet(glyph_style(look.text2, 13) + QString(";background:%1;border-radius:5px").arg(look.card_line.name()));
			store();
		});
		connect(clip, &QLineEdit::editingFinished, this, store);
		connect(remove, &QAbstractButton::clicked, this, [lines, program, row, store] {
			std::erase_if(*lines, [program](const auto &line) { return line.left == program; });
			unfold(row, false, [row] { row->deleteLater(); });
			store();
		});
		if (focus) {
			unfold(row, true);
			(left.isEmpty() ? program : clip)->setFocus();
		}
	};
	for (auto &rule : s.app_name_replacements)
		(*add_line)(split_rule(rule).first, split_rule(rule).second, false);
	for (auto &rule : s.aliases_list)
		(*add_line)(split_rule(rule).first, split_rule(rule).second, false);

	connect(add, &QAbstractButton::clicked, this, [add_line] { (*add_line)({}, {}, true); });
	connect(add_recent, &QAbstractButton::clicked, this, [this, add_recent, add_line, lines, store] {
		auto *popup = new Popup(add_recent);
		for (auto &exe : plugin->recent_apps()) {
			QString file = qs(path_u8(u8path(exe).filename()));
			QString stem = qs(exe_stem(exe));
			bool listed = std::any_of(lines->begin(), lines->end(), [&](auto &line) {
				return line.left->text().compare(file, Qt::CaseInsensitive) == 0 ||
				       line.left->text().compare(stem, Qt::CaseInsensitive) == 0;
			});
			auto *item = new MenuItem(file, listed ? T("Already in the list") : QString());
			item->glyph = G_GAME;
			item->setEnabled(!listed);
			popup->box->addWidget(item);
			connect(item, &QAbstractButton::clicked, this, [popup, add_line, file, stem, store] {
				(*add_line)(file, stem, true);
				store();
				popup->close_animated();
			});
		}
		if (plugin->recent_apps().empty())
			popup->box->addWidget(hint_label(T("No apps seen yet")));
		popup->open();
	});
	connect(more, &QAbstractButton::clicked, this, [this, more] {
		auto *popup = new Popup(more);
		auto *import = new MenuItem(T("Import"));
		import->glyph = G_IMPORT;
		auto *export_item = new MenuItem(T("Export"));
		export_item->glyph = G_EXPORT;
		popup->box->addWidget(import);
		popup->box->addWidget(export_item);
		connect(export_item, &QAbstractButton::clicked, this, [this, popup] {
			popup->close_animated();
			QString file = QFileDialog::getSaveFileName(this, {}, "moment_replays_names.json", "JSON (*.json)");
			if (file.isEmpty())
				return;
			const Settings &now = plugin->settings();
			json out = {{"aliases_list", now.aliases_list}, {"app_name_replacements", now.app_name_replacements}};
			try {
				write_file_atomic(u8path(file.toStdString()), out.dump(2) + "\n");
			} catch (const std::exception &) {
				QMessageBox::warning(this, "Moment Replays", T("The file could not be written."));
			}
		});
		connect(import, &QAbstractButton::clicked, this, [this, popup] {
			popup->close_animated();
			QString file = QFileDialog::getOpenFileName(this, {}, {}, "JSON (*.json)");
			auto text = file.isEmpty() ? std::nullopt : read_file(u8path(file.toStdString()));
			if (!text)
				return;
			json parsed = json::parse(*text, nullptr, false);
			Settings from = Settings::from_json(parsed.is_array() ? json{{"aliases_list", parsed}} : parsed, plugin->env());
			bool has_aliases = parsed.is_array() || (parsed.is_object() && parsed.contains("aliases_list"));
			bool has_fixes = parsed.is_object() && parsed.contains("app_name_replacements");
			if (!has_aliases && !has_fixes) {
				QMessageBox::warning(this, "Moment Replays", T("This file has no naming rules."));
				return;
			}
			commit([&](Settings &next) {
				if (has_aliases)
					next.aliases_list = from.aliases_list;
				if (has_fixes)
					next.app_name_replacements = from.app_name_replacements;
			});
			QTimer::singleShot(0, this, [this] { build(); });
		});
		popup->open();
	});

	refreshers.push_back([=, this] {
		if (!on_page(Naming))
			return;
		int now = plugin->settings().clips_naming_mode;
		mode->set_current(std::clamp(now, 0, 2), true);
		after.set_sub(now == 0   ? T("The app in front when you press the key")
			      : now == 1 ? T("The app you used most during the replay")
					 : T("The OBS scene that was showing"));
	});
	return page;
}

} // namespace mr
