#include "core/Config.h"

#include "core/Bindings.h"
#include "core/Hotkeys.h"
#include "core/Lang.h"
#include "core/Util.h"

namespace Config
{
	namespace
	{
		Settings settings{};

		bool                                  dirty{ false };
		std::chrono::steady_clock::time_point dirtySince{};

		constexpr int kFileVersion = 4;  // 3: modifiers off by default, 4: casting / double tap / hold / frame options removed

		// json key of every bar color
		constexpr std::pair<const char*, RGBA BarColors::*> kColorFields[]{
			{ "frame", &BarColors::frame },
			{ "slotFill", &BarColors::slotBackground },
			{ "keyLabel", &BarColors::keyLabel },
			{ "text", &BarColors::text },
			{ "handMarker", &BarColors::handMarker },
			{ "equipped", &BarColors::equipped },
			{ "cooldown", &BarColors::cooldown },
			{ "chargeBar", &BarColors::chargeBar },
			{ "channeling", &BarColors::channeling },
			{ "noMagicka", &BarColors::noMagicka },
			{ "picked", &BarColors::picked },
			{ "ready", &BarColors::ready },
		};

		template <class T>
		void Read(const json& a_json, const char* a_key, T& a_out)
		{
			const auto it = a_json.find(a_key);
			if (it == a_json.end()) {
				return;
			}
			try {
				if constexpr (std::is_enum_v<T>) {
					a_out = static_cast<T>(it->get<int>());
				} else {
					a_out = it->get<T>();
				}
			} catch (const std::exception& e) {
				logs::warn("Ignoring setting '{}': {}", a_key, e.what());
			}
		}

		template <class T, std::size_t N>
		void ReadArray(const json& a_json, const char* a_key, std::array<T, N>& a_out)
		{
			const auto it = a_json.find(a_key);
			if (it == a_json.end() || !it->is_array()) {
				return;
			}
			for (std::size_t i = 0; i < N && i < it->size(); ++i) {
				try {
					a_out[i] = (*it)[i].get<T>();
				} catch (...) {
				}
			}
		}

		// Next to the mod's other files, so Mod Organizer 2 keeps it in the overwrite folder like other mods' settings
		std::filesystem::path SettingsPath()
		{
			return DataDir() / "settings.json";
		}

		// Before 2.1: Documents\My Games\Skyrim Special Edition\SKSE\SpellHotbarNG\settings.json
		std::optional<std::filesystem::path> OldSettingsPath()
		{
			const auto logDir = logs::log_directory();
			return logDir ? std::optional{ *logDir / "SpellHotbarNG" / "settings.json" } : std::nullopt;
		}
	}

	std::optional<json> ReadJsonFile(const std::filesystem::path& a_path)
	{
		std::ifstream file(a_path);
		if (!file) {
			return std::nullopt;
		}
		try {
			return json::parse(file, nullptr, true, true);
		} catch (const std::exception& e) {
			logs::error("Failed to parse {}: {}", Util::ToUtf8(a_path), e.what());
			return std::nullopt;
		}
	}

	bool WriteJsonFile(const std::filesystem::path& a_path, const json& a_json)
	{
		std::error_code ec;
		std::filesystem::create_directories(a_path.parent_path(), ec);
		std::ofstream file(a_path, std::ios::trunc);
		if (!file) {
			logs::error("Failed to write {}", Util::ToUtf8(a_path));
			return false;
		}
		file << a_json.dump(2);
		return true;
	}

	Settings& Get()
	{
		return settings;
	}

	std::recursive_mutex& Lock()
	{
		static std::recursive_mutex lock;
		return lock;
	}

	std::filesystem::path DataDir()
	{
		return std::filesystem::path("Data/SKSE/Plugins/SpellHotbarNG");
	}

	json ToJson(const Settings& s)
	{
		json j;
		j["slotCount"] = s.slotCount;
		j["columns"] = s.columns;
		j["iconSize"] = s.iconSize;
		j["spacing"] = s.spacing;
		j["slotShape"] = static_cast<int>(s.slotShape);
		j["cooldownStyle"] = static_cast<int>(s.cooldownStyle);
		j["slotOffsets"] = s.slotOffsets;
		j["extraBarAlwaysShown"] = s.extraBarAlwaysShown;
		j["extraBarScale"] = s.extraBarScale;
		j["extraBarPlace"] = static_cast<int>(s.extraBarPlace);
		j["extraBarAnchor"] = static_cast<int>(s.extraBarAnchor);
		j["extraBarOffsetX"] = s.extraBarOffsetX;
		j["extraBarOffsetY"] = s.extraBarOffsetY;
		j["anchor"] = static_cast<int>(s.anchor);
		j["offsetX"] = s.offsetX;
		j["offsetY"] = s.offsetY;
		j["opacity"] = s.opacity;
		j["visibility"] = static_cast<int>(s.visibility);
		j["keyPressShowTime"] = s.keyPressShowTime;
		j["fadeOutOfCombat"] = s.fadeOutOfCombat;
		j["fadedOpacity"] = s.fadedOpacity;
		j["showEmptySlots"] = s.showEmptySlots;
		j["showKeyLabels"] = s.showKeyLabels;
		j["showPageName"] = s.showPageName;
		j["showCooldownText"] = s.showCooldownText;
		j["cooldownReadyGlow"] = s.cooldownReadyGlow;
		j["showItemCount"] = s.showItemCount;
		j["showInMenus"] = s.showInMenus;
		j["menuPosition"] = s.menuPosition;
		j["menuAnchor"] = static_cast<int>(s.menuAnchor);
		j["menuOffsetX"] = s.menuOffsetX;
		j["menuOffsetY"] = s.menuOffsetY;
		j["menuReadyAnchor"] = static_cast<int>(s.menuReadyAnchor);
		j["menuReadyOffsetX"] = s.menuReadyOffsetX;
		j["menuReadyOffsetY"] = s.menuReadyOffsetY;
		j["iconStyle"] = static_cast<int>(s.iconStyle);
		j["spellHotbar2Icons"] = s.spellHotbar2Icons;
		j["magicMenuIcons"] = s.magicMenuIcons;
		auto& colors = j["colors"];
		for (const auto& [key, member] : kColorFields) {
			colors[key] = s.colors.*member;
		}

		j["slotKeys"] = s.slotKeys;
		j["slotCombos"] = s.slotCombos;
		j["slotFirstKeys"] = s.slotFirstKeys;
		j["modifierKeys"] = s.modifierKeys;
		j["modifierEnabled"] = s.modifierEnabled;
		j["modifierToggle"] = s.modifierToggle;
		j["modifierCombo"] = s.modifierCombo;
		j["modifierComboKeys"] = s.modifierComboKeys;
		j["mainBarKeyEnabled"] = s.mainBarKeyEnabled;
		j["mainBarKeyMode"] = static_cast<int>(s.mainBarKeyMode);
		j["mainBarKey"] = s.mainBarKey;
		j["mainBarModifier"] = s.mainBarModifier;
		j["pickEnabled"] = s.pickEnabled;
		j["pickKey"] = s.pickKey;
		j["pickPrevKey"] = s.pickPrevKey;
		j["pickNextKey"] = s.pickNextKey;
		j["pickUseKey"] = s.pickUseKey;
		j["pickPrevBarKey"] = s.pickPrevBarKey;
		j["pickNextBarKey"] = s.pickNextBarKey;
		j["blockGameInput"] = s.blockGameInput;
		j["onlyWhileSneaking"] = s.onlyWhileSneaking;
		j["aimAtCrosshair"] = s.aimAtCrosshair;
		j["individualShoutCooldowns"] = s.individualShoutCooldowns;
		j["castDuringAttacks"] = s.castDuringAttacks;
		j["unfavoriteRemoves"] = s.unfavoriteRemoves;
		j["gearSets"] = s.gearSets;
		j["bindInFavorites"] = s.bindInFavorites;
		j["menuBarKeyEnabled"] = s.menuBarKeyEnabled;
		j["menuBarKey"] = s.menuBarKey;

		j["keyMode"] = static_cast<int>(s.keyMode);
		j["castKey"] = s.castKey;
		j["potionKey"] = s.potionKey;
		j["readyAnchor"] = static_cast<int>(s.readyAnchor);
		j["readyOffsetX"] = s.readyOffsetX;
		j["readyOffsetY"] = s.readyOffsetY;
		j["readyShowPower"] = s.readyShowPower;
		j["readyVertical"] = s.readyVertical;
		j["readyHideMainBar"] = s.readyHideMainBar;
		return j;
	}

	void FromJson(const json& j, Settings& s)
	{
		if (!j.is_object()) {
			return;
		}
		Read(j, "slotCount", s.slotCount);
		Read(j, "columns", s.columns);
		Read(j, "iconSize", s.iconSize);
		Read(j, "spacing", s.spacing);
		Read(j, "slotShape", s.slotShape);
		Read(j, "cooldownStyle", s.cooldownStyle);
		ReadArray(j, "slotOffsets", s.slotOffsets);
		ReadArray(j, "extraBarAlwaysShown", s.extraBarAlwaysShown);
		Read(j, "extraBarScale", s.extraBarScale);
		Read(j, "extraBarPlace", s.extraBarPlace);
		Read(j, "extraBarAnchor", s.extraBarAnchor);
		Read(j, "extraBarOffsetX", s.extraBarOffsetX);
		Read(j, "extraBarOffsetY", s.extraBarOffsetY);
		Read(j, "anchor", s.anchor);
		Read(j, "offsetX", s.offsetX);
		Read(j, "offsetY", s.offsetY);
		Read(j, "opacity", s.opacity);
		Read(j, "visibility", s.visibility);
		Read(j, "keyPressShowTime", s.keyPressShowTime);
		Read(j, "fadeOutOfCombat", s.fadeOutOfCombat);
		Read(j, "fadedOpacity", s.fadedOpacity);
		Read(j, "showEmptySlots", s.showEmptySlots);
		Read(j, "showKeyLabels", s.showKeyLabels);
		Read(j, "showPageName", s.showPageName);
		Read(j, "showCooldownText", s.showCooldownText);
		Read(j, "cooldownReadyGlow", s.cooldownReadyGlow);
		Read(j, "showItemCount", s.showItemCount);
		Read(j, "showInMenus", s.showInMenus);
		Read(j, "menuPosition", s.menuPosition);
		Read(j, "menuAnchor", s.menuAnchor);
		Read(j, "menuOffsetX", s.menuOffsetX);
		Read(j, "menuOffsetY", s.menuOffsetY);
		Read(j, "menuReadyAnchor", s.menuReadyAnchor);
		Read(j, "menuReadyOffsetX", s.menuReadyOffsetX);
		Read(j, "menuReadyOffsetY", s.menuReadyOffsetY);
		Read(j, "iconStyle", s.iconStyle);
		Read(j, "spellHotbar2Icons", s.spellHotbar2Icons);
		Read(j, "magicMenuIcons", s.magicMenuIcons);
		if (const auto colors = j.find("colors"); colors != j.end() && colors->is_object()) {
			for (const auto& [key, member] : kColorFields) {
				ReadArray(*colors, key, s.colors.*member);
			}
			// before "slotFill" the color tinted a black texture: only its alpha showed
			if (!colors->contains("slotFill") && colors->contains("slotBackground")) {
				RGBA tint{ 1.0f, 1.0f, 1.0f, 1.0f };
				ReadArray(*colors, "slotBackground", tint);
				s.colors.slotBackground = { 0.0f, 0.0f, 0.0f, tint[3] };
			}
		}

		ReadArray(j, "slotKeys", s.slotKeys);
		Read(j, "slotCombos", s.slotCombos);
		ReadArray(j, "slotFirstKeys", s.slotFirstKeys);
		ReadArray(j, "modifierKeys", s.modifierKeys);
		ReadArray(j, "modifierEnabled", s.modifierEnabled);
		ReadArray(j, "modifierToggle", s.modifierToggle);
		ReadArray(j, "modifierCombo", s.modifierCombo);
		ReadArray(j, "modifierComboKeys", s.modifierComboKeys);
		Read(j, "mainBarKeyEnabled", s.mainBarKeyEnabled);
		Read(j, "mainBarKeyMode", s.mainBarKeyMode);
		Read(j, "mainBarKey", s.mainBarKey);
		Read(j, "mainBarModifier", s.mainBarModifier);
		Read(j, "pickEnabled", s.pickEnabled);
		Read(j, "pickKey", s.pickKey);
		Read(j, "pickPrevKey", s.pickPrevKey);
		Read(j, "pickNextKey", s.pickNextKey);
		Read(j, "pickUseKey", s.pickUseKey);
		Read(j, "pickPrevBarKey", s.pickPrevBarKey);
		Read(j, "pickNextBarKey", s.pickNextBarKey);
		Read(j, "blockGameInput", s.blockGameInput);
		Read(j, "onlyWhileSneaking", s.onlyWhileSneaking);
		Read(j, "aimAtCrosshair", s.aimAtCrosshair);
		Read(j, "individualShoutCooldowns", s.individualShoutCooldowns);
		Read(j, "castDuringAttacks", s.castDuringAttacks);
		Read(j, "unfavoriteRemoves", s.unfavoriteRemoves);
		Read(j, "gearSets", s.gearSets);
		Read(j, "bindInFavorites", s.bindInFavorites);
		Read(j, "menuBarKeyEnabled", s.menuBarKeyEnabled);
		Read(j, "menuBarKey", s.menuBarKey);

		Read(j, "keyMode", s.keyMode);
		Read(j, "castKey", s.castKey);
		Read(j, "potionKey", s.potionKey);
		Read(j, "readyAnchor", s.readyAnchor);
		Read(j, "readyOffsetX", s.readyOffsetX);
		Read(j, "readyOffsetY", s.readyOffsetY);
		Read(j, "readyShowPower", s.readyShowPower);
		Read(j, "readyVertical", s.readyVertical);
		Read(j, "readyHideMainBar", s.readyHideMainBar);
		Validate(s);
	}

	void Validate(Settings& s)
	{
		s.slotCount = std::clamp(s.slotCount, 1, kMaxSlots);
		s.columns = std::clamp(s.columns, 1, kMaxSlots);
		s.iconSize = std::clamp(s.iconSize, 16.0f, 200.0f);
		s.spacing = std::clamp(s.spacing, 0.0f, 100.0f);
		s.slotShape = static_cast<SlotShape>(std::clamp(static_cast<int>(s.slotShape), 0, 4));
		s.cooldownStyle = static_cast<CooldownStyle>(std::clamp(static_cast<int>(s.cooldownStyle), 0, 1));
		for (auto& offset : s.slotOffsets) {
			offset[0] = std::clamp(offset[0], -kMaxSlotOffset, kMaxSlotOffset);
			offset[1] = std::clamp(offset[1], -kMaxSlotOffset, kMaxSlotOffset);
		}
		s.anchor = static_cast<Anchor>(std::clamp(static_cast<int>(s.anchor), 0, 8));
		s.extraBarScale = std::clamp(s.extraBarScale, 0.3f, 1.0f);
		s.extraBarPlace = static_cast<ExtraBarPlace>(std::clamp(static_cast<int>(s.extraBarPlace), 0, 2));
		s.extraBarAnchor = static_cast<Anchor>(std::clamp(static_cast<int>(s.extraBarAnchor), 0, 8));
		s.opacity = std::clamp(s.opacity, 0.05f, 1.0f);
		s.visibility = static_cast<Visibility>(std::clamp(static_cast<int>(s.visibility), 0, 6));
		s.keyPressShowTime = std::clamp(s.keyPressShowTime, 0.5f, 10.0f);
		s.fadedOpacity = std::clamp(s.fadedOpacity, 0.0f, 1.0f);
		s.keyMode = static_cast<KeyMode>(std::clamp(static_cast<int>(s.keyMode), 0, 2));
		s.iconStyle = static_cast<IconStyle>(std::clamp(static_cast<int>(s.iconStyle), 0, 2));
		s.mainBarKeyMode = static_cast<MainBarKeyMode>(std::clamp(static_cast<int>(s.mainBarKeyMode), 0, 2));
		s.readyAnchor = static_cast<Anchor>(std::clamp(static_cast<int>(s.readyAnchor), 0, 8));
		s.menuAnchor = static_cast<Anchor>(std::clamp(static_cast<int>(s.menuAnchor), 0, 8));
		s.menuReadyAnchor = static_cast<Anchor>(std::clamp(static_cast<int>(s.menuReadyAnchor), 0, 8));
		for (const auto& [key, member] : kColorFields) {
			for (auto& channel : s.colors.*member) {
				channel = std::clamp(channel, 0.0f, 1.0f);
			}
		}
	}

	void Load()
	{
		std::scoped_lock lock(Lock());
		auto             path = SettingsPath();
		std::error_code  ec;
		bool             moved = false;
		if (const auto old = OldSettingsPath(); !std::filesystem::exists(path, ec) && old && std::filesystem::exists(*old, ec)) {
			path = *old;  // read once from the old place, saved to the new one right away
			moved = true;
		}
		if (auto j = ReadJsonFile(path)) {
			FromJson(j->value("settings", json::object()), settings);
			Lang::Set(j->value("language", "english"));  // outside "settings": profiles and resets keep the language
			const int version = j->value("version", 1);
			if (version < 3) {
				settings.modifierEnabled.fill(false);
			}
			if (version < kFileVersion) {
				MarkDirty();  // rewrite without the removed options
			}
			logs::info("Loaded settings from {}", Util::ToUtf8(path));
		} else {
			logs::info("No settings file yet, using defaults");
			Lang::Set("english");
		}
		Hotkeys::Read(settings);
		if (moved) {
			Save();  // also writes Hotkeys.ini
			logs::info("Settings moved to {}", Util::ToUtf8(SettingsPath()));
		} else {
			Hotkeys::Write(settings);  // there before hotkey tools scan (Hotkey Atlas: after kDataLoaded)
		}
	}

	void Save()
	{
		std::scoped_lock lock(Lock());
		json j;
		j["version"] = kFileVersion;
		j["settings"] = ToJson(settings);
		j["language"] = Lang::Current().id;
		if (WriteJsonFile(SettingsPath(), j)) {
			dirty = false;
		}
		Hotkeys::Write(settings);
	}

	void MarkDirty()
	{
		dirty = true;
		dirtySince = std::chrono::steady_clock::now();
	}

	void SaveIfDirty()
	{
		if (dirty && std::chrono::steady_clock::now() - dirtySince > 1s) {
			Save();
		}
	}

	void ResetToDefaults()
	{
		std::scoped_lock lock(Lock());
		settings = Settings{};
		MarkDirty();
	}

	const char* PageName(Page a_page)
	{
		switch (a_page) {
		case Page::kMain:
			return "Main";
		case Page::kModifier1:
			return "Modifier 1";
		case Page::kModifier2:
			return "Modifier 2";
		case Page::kModifier3:
			return "Modifier 3";
		default:
			return IsWeaponBar(a_page) ? "Weapon bar" : "?";
		}
	}
}

namespace Profiles
{
	namespace
	{
		// Names are UTF-8 (typed in the menu); bytes >= 0x80 are parts of non-English letters
		std::string SanitizeName(const std::string& a_name)
		{
			std::string out;
			for (const char c : a_name) {
				const auto u = static_cast<unsigned char>(c);
				if (u >= 0x80 || std::isalnum(u) || c == ' ' || c == '-' || c == '_' || c == '.' || c == '(' || c == ')') {
					out.push_back(c);
				}
			}
			while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
				out.pop_back();
			}
			return out;
		}
	}

	std::filesystem::path Dir()
	{
		return Config::DataDir() / "profiles";
	}

	std::vector<Entry> List()
	{
		std::vector<Entry> out;
		std::error_code    ec;
		if (!std::filesystem::is_directory(Dir(), ec)) {
			return out;
		}
		for (const auto& file : std::filesystem::directory_iterator(Dir(), ec)) {
			if (file.is_regular_file() && file.path().extension() == ".json") {
				out.push_back({ Util::ToUtf8(file.path().stem()), file.path() });
			}
		}
		std::ranges::sort(out, {}, &Entry::name);
		return out;
	}

	bool Save(const std::string& a_name, bool a_includeBindings)
	{
		const auto name = SanitizeName(a_name);
		if (name.empty()) {
			return false;
		}
		std::scoped_lock lock(Config::Lock());
		json j;
		j["version"] = 1;
		j["settings"] = Config::ToJson(Config::Get());
		if (a_includeBindings) {
			j["bindings"] = Bindings::ToJson();
			j["weaponBars"] = Bindings::WeaponBarsToJson();
		}
		if (!Config::WriteJsonFile(Dir() / Util::FromUtf8(name + ".json"), j)) {
			return false;
		}
		logs::info("Saved profile '{}' (bindings: {})", name, a_includeBindings);
		return true;
	}

	bool Load(const Entry& a_entry, bool a_loadBindings)
	{
		const auto j = Config::ReadJsonFile(a_entry.path);
		if (!j) {
			return false;
		}

		std::scoped_lock lock(Config::Lock());
		Settings loaded{};
		Config::FromJson(j->value("settings", json::object()), loaded);
		Config::Get() = loaded;
		if (a_loadBindings && j->contains("bindings")) {
			Bindings::FromJson((*j)["bindings"]);
		}
		if (a_loadBindings && j->contains("weaponBars")) {  // profiles from before 3.0 keep the character's weapon bars
			Bindings::WeaponBarsFromJson((*j)["weaponBars"]);
		}
		Config::Save();
		logs::info("Loaded profile '{}'", a_entry.name);
		return true;
	}

	bool Delete(const Entry& a_entry)
	{
		std::error_code ec;
		return std::filesystem::remove(a_entry.path, ec);
	}
}
