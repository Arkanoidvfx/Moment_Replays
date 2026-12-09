#include "texts.h"
#include "core/settings.h"

#include <QFile>

#include <map>
#include <mutex>

namespace mr {

static std::mutex mutex;
static std::map<std::string, std::string> table;
static std::string loaded = "en";

const std::vector<std::pair<std::string, std::string>> &languages()
{
	static const std::vector<std::pair<std::string, std::string>> list = {
		{"en", "English"},
		{"de", "Deutsch"},
		{"es", "Español"},
		{"fr", "Français"},
		{"it", "Italiano"},
		{"nl", "Nederlands"},
		{"pl", "Polski"},
		{"pt-PT", "Português (Portugal)"},
		{"ru", "Русский"},
		{"uk", "Українська"},
		{"zh-CN", "简体中文（普通话）"},
		{"zh-HK", "廣東話（繁體）"},
		{"hi", "हिन्दी"},
		{"ja", "日本語"},
	};
	return list;
}

static void apply_translations(const std::string &text)
{
	auto parsed = json::parse(text, nullptr, false);
	if (!parsed.is_object())
		return;
	for (const auto &[english, translated] : parsed.items()) {
		const auto *value = translated.get_ptr<const std::string *>();
		if (value && !value->empty())
			table[english] = *value;
		else
			table.erase(english);
	}
}

void load_language(const std::string &code, const fs::path &data_dir)
{
	std::lock_guard lock(mutex);
	if (code == loaded)
		return;
	table.clear();
	loaded = code;
	if (code == "en")
		return;
	// The automatic updater replaces the DLL, so the installed locale can be older.
	QFile bundled(QStringLiteral(":/moment-replays/locale/") + QString::fromStdString(code) + QStringLiteral(".json"));
	if (bundled.open(QIODevice::ReadOnly))
		apply_translations(bundled.readAll().toStdString());
	if (auto installed = read_file(data_dir / "locale" / (code + ".json")))
		apply_translations(*installed);
}

static std::string lookup(const char *english)
{
	std::lock_guard lock(mutex);
	auto found = table.find(english);
	return found == table.end() ? std::string(english) : found->second;
}

QString T(const char *english)
{
	return QString::fromStdString(lookup(english));
}

const char *hotkey_title(const std::string &name)
{
	if (name == "save_buffer_half")
		return "Save short clip";
	if (name == "save_buffer_override_folder")
		return "Save to the alternative folder";
	if (name == "open_last_video")
		return "Open last saved video";
	if (name == "record_alternative_folder")
		return "Start or stop recording into the recordings folder";
	return "Mark moment";
}

std::string hotkey_description(const std::string &name)
{
	// The prefix stays in every language: the installer tells users to filter the hotkey list by it.
	return "[Moment Replays] " + lookup(hotkey_title(name));
}

} // namespace mr
