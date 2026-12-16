#include "core/Util.h"

namespace Util
{
	std::string ToLower(std::string_view a_text)
	{
		std::string out(a_text);
		std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return out;
	}

	std::filesystem::path FromUtf8(std::string_view a_text)
	{
		return std::filesystem::path(std::u8string(a_text.begin(), a_text.end()));
	}

	std::string ToUtf8(const std::filesystem::path& a_path)
	{
		const auto text = a_path.u8string();
		return std::string(text.begin(), text.end());
	}

	std::string ToUtf8Generic(const std::filesystem::path& a_path)
	{
		const auto text = a_path.generic_u8string();
		return std::string(text.begin(), text.end());
	}

	std::string_view Trim(std::string_view a_text)
	{
		const auto first = a_text.find_first_not_of(" \t\r\n");
		if (first == std::string_view::npos) {
			return {};
		}
		return a_text.substr(first, a_text.find_last_not_of(" \t\r\n") - first + 1);
	}

	namespace
	{
		// Loaded plugins by lower case file name, built on first use (the load order doesn't change while playing).
		// Icon lists resolve thousands of keys at startup, so no linear search over the plugin list per key.
		const std::unordered_map<std::string, const RE::TESFile*>& LoadedPlugins()
		{
			static const auto plugins = [] {
				std::unordered_map<std::string, const RE::TESFile*> out;
				if (const auto dataHandler = RE::TESDataHandler::GetSingleton()) {
					for (const auto file : dataHandler->files) {
						if (file && file->GetCompileIndex() != 0xFF) {
							out.emplace(ToLower(file->GetFilename()), file);
						}
					}
				}
				return out;
			}();
			return plugins;
		}

		// Runtime form id of a plugin-local id, 0 if the plugin is not loaded. Light plugins are supported.
		RE::FormID ResolveForm(std::string_view a_plugin, RE::FormID a_localID)
		{
			const auto& plugins = LoadedPlugins();
			const auto  it = plugins.find(ToLower(a_plugin));
			if (it == plugins.end()) {
				return 0;
			}
			const auto file = it->second;
			if (file->IsLight()) {
				return 0xFE000000 | (static_cast<RE::FormID>(file->GetSmallFileCompileIndex()) << 12) | (a_localID & 0xFFF);
			}
			return (static_cast<RE::FormID>(file->GetCompileIndex()) << 24) | (a_localID & 0xFFFFFF);
		}
	}

	std::string ToPluginKey(RE::FormID a_form)
	{
		const auto form = RE::TESForm::LookupByID(a_form);
		if (!form || (a_form >> 24) == 0xFF) {
			return {};
		}
		const auto file = form->GetFile(0);
		if (!file) {
			return {};
		}
		const RE::FormID local = file->IsLight() ? (a_form & 0xFFF) : (a_form & 0xFFFFFF);
		return std::format("{}|0x{:06X}", file->GetFilename(), local);
	}

	RE::FormID FromPluginKey(std::string_view a_key)
	{
		const auto sep = a_key.rfind('|');
		if (sep == std::string_view::npos) {
			return 0;
		}
		auto idText = a_key.substr(sep + 1);
		if (idText.starts_with("0x") || idText.starts_with("0X")) {
			idText.remove_prefix(2);
		}
		RE::FormID local = 0;
		const auto [end, error] = std::from_chars(idText.data(), idText.data() + idText.size(), local, 16);
		if (error != std::errc{} || idText.empty()) {
			return 0;
		}
		return ResolveForm(a_key.substr(0, sep), local);
	}

	std::string NormalizeName(std::string_view a_name)
	{
		std::string out;
		out.reserve(a_name.size());
		for (const unsigned char c : a_name) {
			switch (c) {
			case ' ':
			case '-':
				out.push_back('_');
				break;
			case '\'':
			case ':':
				break;
			default:
				out.push_back(static_cast<char>(std::tolower(c)));
				break;
			}
		}
		return out;
	}

	namespace
	{
		RE::TESRace* LookupRace(RE::FormID a_localID, std::string_view a_plugin)
		{
			const auto dataHandler = RE::TESDataHandler::GetSingleton();
			return dataHandler ? dataHandler->LookupForm<RE::TESRace>(a_localID, a_plugin) : nullptr;
		}

		RE::TESRace* PlayerRace()
		{
			const auto player = RE::PlayerCharacter::GetSingleton();
			return player ? player->GetRace() : nullptr;
		}
	}

	bool InBeastForm()
	{
		// the game's beast form flag: set by the werewolf and vampire lord scripts (and most transformation mods)
		if (const auto controls = RE::MenuControls::GetSingleton(); controls && controls->InBeastForm()) {
			return true;
		}
		const auto race = PlayerRace();
		if (!race) {
			return false;
		}
		static RE::TESRace* werewolf = nullptr;
		if (!werewolf) {
			const auto defaults = RE::BGSDefaultObjectManager::GetSingleton();
			const auto object = defaults ? defaults->GetObject<RE::TESRace>(RE::DefaultObjectID::kWerewolfRace) : nullptr;
			werewolf = object ? *object : nullptr;
		}
		return race == werewolf || CurrentCastingForm() != CastingForm::kNone;
	}

	CastingForm CurrentCastingForm()
	{
		const auto race = PlayerRace();
		if (!race) {
			return CastingForm::kNone;
		}
		static const auto vampireLord = LookupRace(0x00283A, "Dawnguard.esm"sv);  // DLC1VampireBeastRace
		static const auto lich = LookupRace(0x01772A, "Undeath.esp"sv);           // NecroLichRace
		if (race == vampireLord) {
			return CastingForm::kVampireLord;
		}
		if (race == lich) {
			return CastingForm::kLich;
		}
		return CastingForm::kNone;
	}

	bool HotbarOffInBeastForm()
	{
		return InBeastForm() && CurrentCastingForm() == CastingForm::kNone;
	}

	bool OnMount()
	{
		// the rider keeps the mount interaction from getting on until the end of getting off
		const auto player = RE::PlayerCharacter::GetSingleton();
		return player && player->IsOnMount();
	}

	namespace
	{
		struct SceneFaction
		{
			RE::TESFaction* faction;
			std::int32_t    minRank;  // the faction rank from which the actor is in a scene
		};
		std::vector<SceneFaction> sceneFactions;
	}

	void LoadSceneFactions()
	{
		struct Entry
		{
			std::string_view plugin;
			RE::FormID       id;
			std::int32_t     minRank;
		};
		static constexpr Entry kFactions[]{
			// OStimExcitementFaction (OStim NG): joined at rank 0 at scene start, left at scene end
			{ "OStim.esp"sv, 0xD93, 0 },
			// SexLabAnimatingFaction (SexLab, SexLab P+): rank 1 while animating, 2 while walking into place; a
			// finished scene leaves the actor in it at rank 0
			{ "SexLab.esm"sv, 0xE50F, 1 },
		};
		sceneFactions.clear();
		const auto dataHandler = RE::TESDataHandler::GetSingleton();
		for (const auto& [plugin, id, minRank] : kFactions) {
			if (const auto faction = dataHandler ? dataHandler->LookupForm<RE::TESFaction>(id, plugin) : nullptr) {
				sceneFactions.push_back({ faction, minRank });
				logs::info("Hotbar off during {} scenes", plugin);
			}
		}
	}

	bool InScene()
	{
		if (sceneFactions.empty()) {
			return false;  // no scene framework installed
		}
		const auto player = RE::PlayerCharacter::GetSingleton();
		return player && std::ranges::any_of(sceneFactions, [&](const SceneFaction& a_scene) {
			return player->GetFactionRank(a_scene.faction, true) >= a_scene.minRank;
		});
	}

	const char* Incapacitated()
	{
		const auto player = RE::PlayerCharacter::GetSingleton();
		if (!player) {
			return nullptr;
		}
		const auto state = player->AsActorState();
		switch (state->GetLifeState()) {
		case RE::ACTOR_LIFE_STATE::kBleedout:
		case RE::ACTOR_LIFE_STATE::kEssentialDown:
		case RE::ACTOR_LIFE_STATE::kUnconcious:
		case RE::ACTOR_LIFE_STATE::kRestrained:
		case RE::ACTOR_LIFE_STATE::kDying:
		case RE::ACTOR_LIFE_STATE::kDead:
			return "bleeding out / down";
		default:
			break;
		}
		if (player->GetActorRuntimeData().boolBits.all(RE::Actor::BOOL_BITS::kParalyzed) ||
			player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kParalysis) > 0.0f) {
			return "paralyzed";
		}
		if (state->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal || player->IsInRagdollState()) {
			return "knocked down";
		}
		if (player->IsInKillMove()) {
			return "in a kill move";
		}
		return nullptr;
	}

	bool HotbarOff()
	{
		return HotbarOffInBeastForm() || OnMount() || InScene() || Incapacitated();
	}
}
